# Remaster pipeline

The user approved this pipeline on 2026-10-21 and requested a proper remaster workflow with a reviewer and retained artifacts. The first asset was the harbor hut. The [workflow study](../reports/content/2026-10-remaster-research/README.md) explains the design. Claude needs checks to follow another person’s design, tends to grade its own work generously and optimizes for a metric once it becomes a target.

## How it works now

### Purpose and roles

**The original spirit, the modern performance** (2026-11-01): "To copy bad things that were done then just because there were not enough computing resources, we should not have to do it. We should try to make the game modern, use modern graphics, particle capabilities, rendering and try to use the old style of new opportunities to stretch the new ones". From the original we take the style, concept and spirit: the idea of the thing and place, proportions, the main detail, palette, mood, roughness of form as a character. Everything that is in the original - a consequence of the limitations of iron 2002 year, do not copy, and do as in life by means of a modern engine:
- polygons instead of faceted and flat shapes;
- real water, fire, smoke and vapor particles and shaders instead of the picture on the plane;
- light, shadows and reflections of the render instead of light drawn in texture;
- materials with relief and shine instead of one color picture.

How to distinguish: the artist of the original would do so if he had our render? Water drawn on the boiler cover is a limitation; olive-brown tree and dirt in the seams - the plan. Black dip in the shingle is light in texture: in the real dip you can see what is underneath it, and above the residential house it is (illuminated user, 2026-11-02, [`city-roof-volume`](../reports/content/remaster/city-roof-volume/README.md#decision-on-the-gut-of-failure)). For design, the standard is the original, for physics (water, fire, light, reflections, wear) – reality: such things are checked with how they look in life, not with the numbers of the original.

**Concept, not the small details** (user, 2026-11-13, on the frames of grass on the edge of)the "rocks: super in detail do not need to repeat the original. We need to transfer the spirit, the concept, the color scheme, but make it more alive, modern, with modern technologies". What does this mean:

- we take the design of the place and the family of colors, not pixels: a stroke to a stroke, brightness to brightness at the same points of the frame do not reduce;
- the difference with the original in detail is not a flaw; fault – when a plan, gamma or mood is lost;
- it takes time for the concept to become more alive (movement, light, volume), and not to fit.

**The goal is the same Gothic, only better done** (user-generated 2026-10-21). The idea, proportions and mood are taken from the original, the execution is your own and better in the craft. Remove or replace the main part, change the proportions - only with the consent of the user ([content-style.md](content-style.md#building-before-texture)). Adding details and improvements while preserving the atmosphere is possible without separate consent (user, 2026-10-24: "We can improve various aspects while preserving the atmosphere. We can add various details and improvements freely"); where — [world-plan](world-detail-plan.md).

| Whoa | What it does |
|---|---|
| User | Makes decisions at the gate: save list for a new type of buildings, concept, result in the game, inclusion of a set. His words are written in the decision journal verbatim |
| Executive | Visual work: design sheet, concept, prompts, selection, processing, shooting, their code ([AGENTS.md](../AGENTS.md)). Leading an Asset on Skill [`remaster`](../.agents/skills/remaster/SKILL.md) |
| Reviewer | A separate agent with the ability to check images in pure context using protocol [`remaster-reviewer`](../.claude/agents/remaster-reviewer.md). Only the package sees: save list, rejected defaults, measurements, pictures. He doesn't see the correspondence and doesn't know what frame we're on |

Choose the performer, generator and reviewer according to the capabilities needed at the stage. Use a fresh context to generate a concept and keep the exact prompt and paths to results.

### Unit of work - Asset

Asset - building, set of items, quarter or general material. Everyone has their own `reports/content/remaster/<ассет>/` folder in git and manifest `asset.json`. The [`scripts/content/remaster.py`](../scripts/content/remaster.py) tool creates a folder of templates, enters source codes, makes reviewer packages, summarizes verdicts, writes decisions and checks readiness for the next stage.

**Each texture belongs to one Asset.** Texture, which stands on buildings of different types or quarters, is a common material, it has its own asset. For example, the roof of `ROOF_01` lies on the huts of the port and on the houses near the market. Her plan sheet collects all the places she stands. Asset of the building shows the general textures in his frames, but the reviewer considers them `context`. All textures of the city by assets — [turn-up](#rework-queue).

**Sets.** The `compose --without <часть>` key leaves part of the composite set behind to be replaced by a new one. Asset is assembled on the basis of the original (`"base": "original"` in `build.json`): in its set only its textures. For shooting in the game, sets of several Assets are connected: `building_set.py compose <набор> <часть>…`. One texture in two parts - a mistake. Part can be a ready-made composite set: a working set plus one new part. Composition is written in `composition.json` set.

### Stages and gates

| # | Stage | What's going on | Review gates |
|---|---|---|---|
| 0 | Measurement and shooting of the original | Photos of the original during the day, geometry, UV, dimensions, texture census; original textures in the native size and the view ×4 through Real-ESRGAN ([`original_view.py`](../scripts/content/original_view.py)) and the model next to it – what is drawn in the texture and what is worth a separate model | — |
| 1 | Original design sheet | `intent.md`: place, main detail with measurement, silhouette and proportions, features "design / limitation / both", voltage, **atomic preservation checklist**, "Retreats: no" | **V1** — user confirms the list of preservation of the first building of the new type |
| 2 | Concept of the building | `concept.md`: design, materials, aging, what is voluminous, what is drawn; references to [city-biblioth](khorinis-art-bible.md) and the design sheet | — |
| 3 | Concept | 2–3 full Brief in the Fresh Context of Generation | **RR1** reviewer on the save list → **V2** user accepts the concept |
| 4 | Textures | The corrected concept in the same thread; in each edit, the save block is "repeated". Material sheet and wall layout by measurement | **RR2** reviewer |
| 5 | Processing | `build.json` → [`building_set.py`](../scripts/content/building_set.py): Lanczos in 1024², joints permitted axes, colour by materials original numbers, maps (from color or from [model](#material-from-the-model)), set in staging | Numbers are limiters: the exit beyond the limit is recorded, the threshold in the asset problem does not change |
| 6 | In-game verification | Couples "original \| ours" from one camera, in one light, from afar and near the main detail | **RR3** blind reviewer |
| 7 | Verdict | The user looks at pairs together with the table of the reviewer | **V3** user; inclusion in the working content - its separate solution: `building_set.py compose` sets of assets and items, then `building_set.py enable`. Between them are the caches of their GLB in the staging set: for movable tables and cabinets (`movable-vobs.csv`) `scripts/convex-parts.sh content <staging-набор>`, composite collision [`furniture_parts`](physics.md); for destructible barrels, boxes and fences (`destructible-vobs.csv`) `scripts/fracture.sh content <staging-набор>`, [fragments](own-content.md#how-it-works-now). Its wooden thing breaks into its parts: before `pack` of its fragments, `model.debris.glb` builds a generator (port box - `rigging_set.py debris`), and the cutting writes a version of the machine 3, [note](../reports/content/2026-11-wood-fracture/README.md#cutting-the-3-version-and-box-debris). Without fresh cache, `enable` refuses and calls the right command |

`remaster.py check <ассет> --stage <этап>` it lists what is missing for the transition. A refusal at any gate returns the asset to the stage where the cause originated. Every rejection adds up [default-list](remaster-defaults.md).

### Material from the model

The material collected from the parts (shale, shingle, boards, timber, stone, carving) is made by the model in Blender, not by the picture `image_gen`. The first such material is the `ROOF_04` (2026-10-21, user rating: it "turned out to be super cool."). The generator kept the shape poorly: count, layout, holes, thickness, local shape instead of typical. In the model, geometry gives the shape, and only the shallow surface of a stone or wood remains from the generator.

General part - [`piece_bake.py`](../scripts/content/piece_bake.py) with stage [`piece_scene.py`](../scripts/content/mesh3d/blender/piece_scene.py). The script of the material lays out its parts and writes the layout:
- texture period in meters, it may not be square;
- surface;
- for each part - the contour, the lower and upper plane and members of the face shape: bending, waves of fiber or chip, distortion, rounded edge.

The scene builds parts with copies across the edge of the period and writes passages. The script of material puts wear on these passages. Materials:
- horn `ROOF_01` — [`shingle_bake.py`](../scripts/content/shingle_bake.py);
- underside `ROOF_INSIDE_01` — [`inside_bake.py`](../scripts/content/inside_bake.py);
- slate `ROOF_04` — [`slate_bake.py`](../scripts/content/slate_bake.py);
- tree of the city `city-timber`: frame timber, ship timber, simple and carved boards, boards with slits — [`timber_bake.py`](../scripts/content/timber_bake.py); there balcony `WOODBEAM_01`;
- walls of the hut of the port `harbour-hut`: standing boards with cracks, they also have a small window, a pediment of boards inflected with a wavy edge — [`hut_bake.py`](../scripts/content/hut_bake.py). The board is its own detail of the grid of heights; and what's off the board is down under the black substrate, so you get the cracks and the joints.
- stone base of half-timbered `market-house` (`FACHWERKBASEMENT_EMPTY_01`, `_WINDOW_01`, `_CHAIN_01`): crushed layered butt in torn rows - plates with wedges and lenses, small stones in wide seams a threshold bar with a nest of beams, two rows of hewn blocks near the ground, hewn frames of the window and loopholes, rings and chains — [`basement_bake.py`](../scripts/content/basement_bake.py). These are sets up to `market-14`: accepted `market-15` — [editing](#editing-the-original-texture). A square is one grid of heights, cut into details in stripes; what stone in a pixel, says the grid of layout marks. Color in the height bands is aligned to the measurements of the original smooth reinforcements, without steps.
- upper floor of the `market-house` (`WALL_03`, `WINDOW_03`, `WALL_04`, `WALL_05`): hewn oak frame over lime plaster, whitewashing with spots on olive soil mold under the rigs and streams (brightness in the quantiles of the original), fiber along each detail, a gap of drying at the timber, gelled in the knots, shutters from boards on strip loops — [`fachwerk_bake.py`](../scripts/content/fachwerk_bake.py). These are sets up to `market-14`: accepted `market-15` — [editing](#editing-the-original-texture). The surfaces are read in the assembly by the coordinates of the part, so that one detail of the grid heights carries everything.

The face too small for the members of the form (hewn timber with cracks), is given by a grid of heights: `piece_bake.grid_piece`, height in `.npz` under the key `h<id>`. The beam is built in proportions of the texture itself (0,5 × 1,0 m): the game stretches it along the beam about 3,4 times as the original, so the nails in the texture remain round as the original. The view from the street stretches the model in the same way (`stretch`) to make the dummy judged in game proportions.

Procedure:
1. Setting by measurement of the original. Each part is a body with its own thickness, inclination, bending, edge, chips and cracks. Copies over the edge of the square make the texture seamless. The holes in the material are the cutout in the parts, underneath the crate and the darkness.
2.  Cycles passes: surface color from `image_gen`, shading at two distances, normal, position, part number, light of the sky above the stingray. The camera can be tilted up the slope: the ends of the thick parts are visible, seamless is preserved.
3. Wear on the model masks, not noise: moss in the cracks and under the edges of the rows, lines of seams, flows from tails, wet spots.
4. Maps from the model: normal and roughness from wet - engine glare (full below 0,5, no higher than 0,8) falls in parts. `remaster.py import --tool … --map normal=… --map roughness=…` keeps them next to the albedo, `"maps": "source"` in `build.json` takes them instead of cards of color.  `"size": 2048` ’s wide texture in `build.json` retains a trifle: a shingle on 13,4 m in 1024 pixels would lose half the fiber.
   The normal map is designed as part of the material (user rule 2026-10-23): it conveys a realistic volume and texture. Relief of two scales - the shape of parts (stone, seam, board, timber) and texture (slice, layer, fiber). The force is checked against the received material of the same kind by the median of the inclination: the base boot 16°, the 11,5° slate, the hut boards 9°. The volume is checked in the game in the shadow and in oblique light.
5. Preview from the street with the same glare quenching as in the engine, — [`material_preview.py`](../scripts/content/mesh3d/blender/material_preview.py). Decides in-game shooting.

**The concept of such a material is a dummy from Blender** by measuring the original, not the `image_gen` (image user decision 2026-10-21). It immediately shows the shape, the score and the layout.  `image_gen` image remains for mood and complex objects. The squirrel is shown in two ways:
- square of texture in simple colors under the light of the sky — `shingle_bake.py blockout`;
- street view of the texture 3 × 3, general and close — `render --street`;
- the bar - a square of texture in oblique light (`render --sun`) and a wall of such bars, stretched, as in the game.

**Light in color.** Baked sun worsens the picture in the game: the light is double and does not coincide with the sun, which moves. Shading without direction (slits, edges of rows, sky above the ramp), dirt and moss engine itself will not count: for it the roof is a flat polygon. The rule "in color - only shading without direction" is tested by a pair of A slates (with the sun) and B () without 12:00 and 18:30 (2026-10-22):  B and A are not distinguishable on any 12 camera. So, baked sun is not necessary, slate goes without it.

### Editing the original texture

The surface, which does not need to be laid out into parts, can be made by editing the most original texture: plaster, butt, lime. So decided the user 2026-10-23, the rule is in [own-content.md](own-content.md), the line "Border with the original". The first such asset is `market-house`, a set `market-15`. User accepted his 2026-10-24: "Accepted". Procedure:

1. `image_gen` gets the original texture and brief: the same layout, the same dirt, smaller and clearer texture. Texture lies PNG in an empty intelligence catalog, not in a git.
2.  [`edit_texture.py`](../scripts/content/edit_texture.py) script starts like this: `EDIT ORIGINAL OUT --period W H --tilt T`. The generator takes the color to warm and yellow, lubricates moss into brown and dries the smallest grain into "pepper". So the script collects the cards like this:
   - **light** stains around 1,5 cm and **shade** of each pixel - from the original;
   - **light finer** — from the edit, its smallest ripples are weakened to 0,4;
   - **relief** — fine editing light, adjusted to the median inclination: plaster and timber 8°, boot 11°. At 14°, ripples went on the blocks of the cap.
3. Import: `R import … --role texture` with cards. Register entrance `original texture <имя>`. Such a resource is derived from the original: it is suitable for a remaster, there is no complete game in its entirety.  `build.json` by texture `"maps": "source"`.

**Texture Only** — the same way in a pack, for an asset, where the shape of all textures is correct and only the craft is lacking ([pilot](../reports/content/remaster/harbour-quay/README.md), `harbour-quay`, 2026-10-24). The concept is the original, R1 pp2 no, decides R3 texturally. [`texture_only.py`](../scripts/content/texture_only.py):
- `prepare` writes the generator entrance, brief from the city table (what is drawn, color, wear) and layout. The strip (the curb 8:1, the bar 4:1) he cuts into pieces and folds into the canvas of the generator, the rest gray;
- `assemble` collects the edit back to the original form in its resolution, further — `edit_texture.py`.

 `edit_texture.py` for a pack like this:
- `--relief-size .025 --relief-blur .01` — relief from the shape, not from the pattern of the generator: grass worms and buta strokes otherwise ripple in the shade;
- the shade is taken no smaller than half the pixel of the original: the stretched original rings with color on each seam, and the pixel hue painted a red border;
- in the dark pixels of the original shade - a large spot.

The pattern that the generator draws in light (wavy strokes on the retaining wall), the processing does not remove: such a texture is remade by editing.

The layout remains the layout of the original with all its features. Reviewer R3 noted `market-15` too flat cap blocks ([default 9e](remaster-defaults.md)) and found the same in the original: a clearer layout pattern only shows.

### Editing the geometry of the world

The volume that the original drew on the plane of the world's mesh (steps, roof failures, edges) is made by editing a piece of the converted world. Edit – Blender script in git with one `edit(ctx)` function over a piece mix. Now seven:
- [`harbour_stairs.py`](../scripts/content/world/harbour_stairs.py) — 12 steps instead of ramp, piece `NEWWORLD/1_-1`, set `stairs-3`;
- [`roof_holes.py`](../scripts/content/world/roof_holes.py) —  `ROOF_01` failures through, piece of `NEWWORLD/0_-1`, set `roofholes-2`. Contours of failures - `data/content/world/roof01-holes.json` (`roof_holes_layout.py`), materials — `roof_hole_shade.py`;
- [`roof_edge.py`](../scripts/content/world/roof_edge.py) — ends of gontins on eaves and steps of rows on pediments of port huts, pieces of `0_-1` (after dips) and `0_0`, set of rows on pediments of port huts `roofedge-1`. The ends are standing on the seams of `roofs-8`: layout — `data/content/world/roof01-shingles.json` (`roof_edge_layout.py`);
- [`crane_deck.py`](../scripts/content/world/crane_deck.py) — edge boards and flooring linings of four port cranes, pieces of `-2_-2`, `-2_-3`, `-2_-4`, `-1_-1`, `-1_0`, set `cranedeck-1`. Floor across the border pieces read from adjacent chunks of base;
- [`harbour_stairs_kasern.py`](../scripts/content/world/harbour_stairs_kasern.py) — two marches on the 8 steps on the ascent from the port to the barracks, a piece of `0_0`, set `stairskasern-1`; lower march - trapezoid, each stage its own painted period, the normal ramp.
- [`city_roof_holes.py`](../scripts/content/world/city_roof_holes.py)  [`city_roof_edge.py`](../scripts/content/world/city_roof_edge.py) - dips and edges on all roofs of the city's shingle pieces of `0_-2`, `0_-1`, `0_0`, `1_-1`, `1_0`, set `cityroofs-1`. This is `roof_holes.py` and `roof_edge.py` with a city frame and modes that the pilot didn't need: dips on every square of the texture of the large ramp, the closed dark bottom of `OWN_ROOF_HOLE_DARK` there where there is no inner skin, rail and rafter only under the gun, the neighbor of the panel is only a triangle in its plane, the boundary of the piece and the face facing down is not the edge. Light and smoothed normality of new vertices these edits are taken from the original surface at their point (`world_bpy.SurfaceLight`, `keep_own_light`): the light of the nearest vertices of the base, which `bake_light` shines other edits, on long triangles of large roofs gave the shingle darker on the surface 7–42 %. With default options pilot and pieces M2 they are reassembled into the same triangles, colors and normals.

The edit gets `ctx`: a piece mesh, a substrate, a world name and a piece (`ctx.chunk`, `<x>_<z>`), a folder of the pieces of the base (`ctx.base_chunks` to read the neighbor) and `ctx.allow_open`.

Tool — [`world_edit.py`](../scripts/content/world/world_edit.py):
- `take <МИР>/<x>_<z>` copying a piece of database to a work folder outside git `~/.local/share/gothic-ai/world-edit/`. With `--gui` opens it to Blender with substrate.
- `build <id>` applies to the **starting-point** piece of the database the entire list of edits to the record in order. Therefore, the edits of different steps in one piece add up, and not rub each other. `--edit` adds an edit to the list, `--from <id>` takes a list of another entry of the same piece.
- The original is in the scene with a substrate: frame, not selected, not rendered. Before exporting and before saving `.blend`, it is removed. With `--gui`, the edited piece opens in Blender, without issue.
- The baked light of the tops after edits is put by the instrument itself (`world_bpy.bake_light`): at the top of the base - its light from the base, at the new - the average for the four nearest peaks of the base with a weight by distance.  glTF Blender 5.2 exporter wrote `COLOR_0` only for the first piece of material the rest have white 1,0 (2026-10-30, M found2); `world_bpy.keep_vertex_light` it's correcting and writing RGBA.
- After Blender, the piece is rewritten as a converter ([`chunk_canon.py`](../scripts/content/world/chunk_canon.py)): the original triangle, which the edits did not touch, is taken from a piece of the base of bytes into bytes - the corners, their order, `order`, `flags` and `lightmap` triangle. New and modified triangles lie in separate primitives without the `order`. Exports Blender changed the bits of normals 98 % of the original angles and lost `order`, `flags` and `lightmap`. The engine then repackaged the slugs of all the materials of the piece around the world, and the triangle counter per frame in C1 galloped in angles by ±100–200 found (thousand 2026-10-30M2).
- `build`  `build-region` and to edit mark the original triangles that Blender discarded. Before checking, the tool returns them from the base. When editing, such a triangle follows its vertices or the remaining side of the bilateral pair. If it cannot be restored, the assembly is completed with cause and output 1.
- Briefing before issuance (`chunk_glb.py`):
  - the vertices at the border with neighboring chunks (total `_VERTEX`) are not shifted or lost;
  - there are no new open ribs, except those that were in the original and that the editing announced itself through `ctx.allow_open`: the outline of the retracted, the sides of the steps, free-standing beams. Only the contour of the transferred faces is declared - ribs, which have one facet in the set. The rib shared by the two faces of the set remains under test, so the hole inside the new geometry is caught;
  - every material in the `world.json` base `materials.json` set (`--materials` - Another under staging);
  - baked vertex light (`COLOR_0`, Gothic light, read by the engine) at each angle of the original geometry is the same as in the base, with accuracy up to byte;
  - the original triangle with `order` is the same as the base triangle with this `order`, byte-to-byte, with `flags` and `lightmap`; the original triangle, which was not touched by the edits, was not left without `order`;
  - report: triangles and area by materials, before and after, with the marking of materials without collision.

  Violation - 1 output with causes, nothing is given out.
- The past piece falls into `content-staging/<набор>/worlds/<МИР>/chunks/`. If it matches the triangles, UV, normals, color and materials, the file is not rewritten.  `kind: worldchunk` 's record in `data/content/world-edits.jsonl` stores:
  - chunk of the base SHA-256;
  - edits in order: SHA-256 script, `PARAMETERS`, `INPUTS` data files with SHA-256, number of declared edges;
  - reconciliation and SHA-256 output.
- The set of files is also included with the set ([`world_cook.py`](../scripts/content/world/world_cook.py)D3 [landscape-plan](landscape-plan.md#d3-task-wise)): the set index is deleted before the piece is written `chunks.wci`, `content-convert cook-world` bakes the folder of the set in a temporary folder, `verify-cooked-world` compares it, then next to each piece of the set lies its `.wcb`, next to the set of `cloth.wcl` fabric and the last index. Converter: `--converter`, otherwise `CONTENT_CONVERT` `Jivat/build/jivat/content-convert`. Without it, the piece is still issued, the set remains without an index and outdated `.wcb`, and one line calls the command `world_edit.py cook <набор>/<МИР>`, which will bake it later. The database is only read: `.wcb` piece of the base does not depend on edits.
- `check`  `compare` – Comparison and comparison of two pieces without Blender.
- `build-region` the chunks of a rectangle are ruled by one surface: the joints between them are free, only the external boundary is fixed, the open ribs are checked throughout the site, the record is `kind: worldregion`. How it works - in the description [`world_region.py`](../scripts/content/world/world_region.py), [step2 landscape-plan](landscape-plan.md#plan-and-log).

Limitation: a hole in the bilateral geometry of the reconciliation does not see. There's a rib in common with four triangles, and after removing one, there's three instead of one. In a piece of `1_-1`, these 243 ribs are branches `NW_NATURE_BRANCH_01`. The collision of the reconciliation does not check: the report marks materials without collision, the walking checks the test bench in the game.

Reassembling the stairs gives `stairs-3` bytes in bytes. The failures coincide geometrically: the exact boolean from launch to launch changes the order of the roof tops. Tests — `scripts/content/world/test_world_edit.py`. A synthetic world of two pieces checks the shift of the boundary vertex, a hole, a hole inside the announced set, an unknown material and the addition of two edits. Reassembly of both records is checked with the pieces issued. Two more runs put on top of the record editing with a hole: the stairs without the largest step, the dips without 20 of the largest walls. Both should be allowed to leave 1. Without a database and sets, these tests are skipped.

### Interactive world editor

For Xardas, run `python3 scripts/content/world/world_project.py edit` or open `~/.local/share/gothic-ai/world-tools/World-Editor.command`. Use `play` or `Play-Preview.command` to try the latest export. See [storage and recovery](world-storage-plan.md) for private backups, commit pins and rollback. The managed editor shows the last NAS acknowledgement and pending saves. The project is local and only one editor can write it.

For a separate region, use [world_editor.py](../scripts/content/world/world_editor.py) for manual edits to a rectangle of converted world cells. It reads the base with the active content overrides and opens a local Blender project. The project saves the editable geometry and the original vertex mapping. Launch the script again to reopen the project with its tools. Opening the blend alone does not register the panel.

```sh
blender --factory-startup --python scripts/content/world/world_editor.py -- \
  --base "$JIVAT_BASE" --content "$JIVAT_CONTENT" \
  --region NEWWORLD/4,-4,5,-4 --project "$NEW_PROJECT" \
  --converter "$CONTENT_CONVERT"
```

Use a new project directory for each region. Use the same region syntax as `world_edit.py build-region`. For a different set, change the input content directory and use a separate project. The converter checks object placement. The terrain-only path also works without a converter.

- In the 3D View, open **N → Tool → Gothic · Мир**. Choose the entire landscape or isolate ground, rock or water. Select vertices, press **G** to move and **O** for proportional editing. To move an embedded fir, select part of it in Edit Mode and use **Выделить ель целиком**. The editor recognizes complete groups of trunk and branch islands for the two supported fir sizes.
- Press **Tab** to return to Object Mode. Select a static mesh, use **G** or **R**, or place the 3D cursor with **Shift + right click** and use **Копия в точку курсора**. Enable mesh collision before copying if needed. **Опустить на поверхность** aligns the lowest vertex to the first surface below the object’s pivot area. Check the result on slopes and over water.
- **Сохранить проект** saves the blend. **Выгрузить для игры** validates the current scene and redirects `world-previews/Xardas/latest` (or `<project>/latest` for standalone projects) to a new preview folder. Start the game with that path as `JIVAT_CONTENT`. Use the original content path to return to the original world. There is no game switch or installation step.
- The editor reuses unchanged assets through symbolic links. Keep the source content available and treat the preview as read-only. Source fingerprints cover the edited and adjacent cells, world metadata and object layers. A stale input or failed check leaves the previous preview selected. The game reads changed GLBs directly. The preview omits the cooked index and dependent bundles.

**Limits.** Move existing vertices without changing topology, UVs or materials. Points shared with the surrounding landscape must stay fixed. Vertex light is preserved. The editor shows base textures, eligible static leaf VOBs with base meshes and a still reference for the main recorded waterfall. Mesh additions in other VOB layers, dynamic objects, custom model replacements and game shaders are outside the preview. Editing a river does not regenerate the ST-FLIP recording. Use the scripted build path above for topology changes and publication.

#### Live edits with Codex

Append `--live` after the project arguments above to share the open 3D View with a local client on macOS or Linux. The Xardas launcher in `~/.local/share/gothic-ai/world-tools/World-Editor.command` includes it. Open **N → Tool → Gothic · Мир → Codex · Live**. The panel shows the last accepted command. **Пауза** blocks further edits while you work by hand. You can still inspect the scene. **Включить** resumes the bridge. Omit the flag for a private session. Opening another file disconnects the bridge.

Select a static object in Object Mode or vertices on Landscape in Edit Mode and describe the desired change in chat. The agent can also use the 3D cursor as a target. Each accepted batch appears in the viewport as a single undo step. Saving the project and exporting the game preview remain manual.

The [client](../scripts/content/world/world_live.py) reads and writes JSON in the project's private `.codex-live` directory. Only one live editor can own a project. The [Blender timer](../scripts/content/world/world_live_bpy.py) checks for work every 150 ms on the main thread. It accepts scene queries and position edits, with no socket, script execution or remote save command. Use a trusted local project directory. A revision belongs to one session. Inspect again if the selection, geometry or transforms changed or after a pause. Finish modal tools before sending an edit and keep Global Undo enabled.

```sh
python3 scripts/content/world/world_live.py status
```

For example, with Landscape vertices selected, the following raises them by 10 cm in the open project.

```python
# Run with PYTHONPATH=scripts/content/world from the repo root.
from world_live import call

project = '~/.local/share/gothic-ai/world-edit/Xardas'
scene = call(project, 'inspect')
assert scene['mode'] == 'EDIT_MESH' and scene['active'] == 'Landscape' and scene['vertices']
call(project, 'edit', dict(revision=scene['revision'], label='Raise selection 10 cm',
                           vertices=[[i, 0, 0, 10] for i, x, y, z in scene['vertices']]))
```

- `inspect` returns positions in Blender axes (Z up, centimetres), Euler angles in radians, selected objects, selected edit vertices, embedded fir groups and protected border indices. `mesh` also returns all Landscape points, faces as `[i, j, k, material_index]` and material classes.
- `edit` accepts a JSON object on stdin in the CLI. Supply a fresh `revision`, a short `label`, and `vertices` as `[index, dx, dy, dz]` or `objects` as `{"name": "...", "delta": [dx, dy, dz], "yaw": 15, "copy": true}` entries. Yaw is an optional relative angle in degrees. Copies use the panel collision setting. Object changes require Object Mode. Invalid batches roll back. The normal export checks still apply.

### Reviewer

Protocol - in the definition [`remaster-reviewer`](../.claude/agents/remaster-reviewer.md):
- yes/no/not "visible answers" for each save list item, with the area in the picture and the proof line;
- all other differences with severity ("blocker / noticeable / small thing") and indication of how to confirm the measurement;
- evaluation of criteria by "saying: worse/same/better/not visible".

The result is considered by the rule, not by impression. Any "no" on the save list or any blocker is a failure. "Not seen" is not considered passed.

At the 6 stage, the packet is made in two orders: our frame is first, then second. The score is set by verdicts that coincide in both orders, the rest is marked "controversial" and goes to the user.

**Sizing.** The reviewer is not trusted until he has passed [calibration](../data/content/remaster/reviewer-calibration.json): he must skip the accepted user and reject the rejected, for the right reason. The set is rerun after changing the reviewer’s model, picture model or reviewer’s prompt. If the reviewer misses the rejected, the questionnaire is corrected, not the threshold.

### Artifacts and Where They Are Located

| What | Location | V git |
|---|---|---|
| Manifest, design sheet, concept, decision log, assembly specification | `reports/content/remaster/<ассет>/` | yes |
| Reviewer's verdicts, package, reduced pair | `reports/content/remaster/<ассет>/reviews/<id>/` | yes |
| Comparisons for the user (JPEG ≤1 MB) | `reports/content/remaster/<ассет>/` | yes |
|  `image_gen`: PNG + JSON (prompt, time, thread, parent, C2PA) | `~/.local/share/gothic-ai/content-sources/<ассет>/`, reading | no; two copies of the night task: on NAS and on dev-ubuntu `~/gothic-ai/content-backup/sources/<ассет>/`, reconciliation SHA-256; copy-command — `remaster.py backup` |
| Recipes and attempts with SHA | `data/content/remaster/<ассет>.jsonl` (`registry.py check`) | yes |
| The original frames and our full size, full reviewer packages prepared PNG | `~/.local/share/gothic-ai/remaster/<ассет>/` | no; copy on NAS night assignment |
| Play-in kit | `~/.local/share/gothic-ai/content-staging/<набор>/`; next to GLB lie its `.convex-parts` and `.fracture` caches and `.debris.glb`, `compose` carries them along with it | no; reassemble; copy on NAS night assignment |
| Editing pieces of the world: edit scripts, registry `world-edits.jsonl`; editing-folder | `scripts/content/world/`, `data/content/world-edits.jsonl`; `~/.local/share/gothic-ai/world-edit/<id>/` | scripts and registry -- yes; work folder - no, copy on NAS night assignment |
| Working content | `~/.local/share/gothic-ai/content/`  Mac: `materials/`, `meshes/`, `enabled.json` with composition; play reads without him `JIVAT_CONTENT` | no; copy-piece staging; copy on NAS night assignment |

Night [`scripts/content/archive_nas.py`](../scripts/content/archive_nas.py) (`run`) task complements `/Volumes/shared/gothic-ai/content-archive-mac`: first the source file-by-file, then tar without compressing the folders of sets, frames and edits of the world, working `content` entirely; verifies SHA-256 by reading with NAS and copies the source code to dev-ubuntu. `python3 scripts/content/archive_nas.py status` shows the missing and changed units and volume without the NAS; `plist --hour 4 --minute 30` prints agent for separate installation by lead. Get one back: `tar -xf /Volumes/shared/gothic-ai/content-archive-mac/content-staging/<набор>.tar -C <папка-восстановления>`. Journal - `~/Library/Logs/gothic-ai/content-archive.log`, outcome — `~/.local/share/gothic-ai/content-archive/last-run.json`.

 `image_gen` source cannot be reassembled: the generator does not have a seed. Therefore, every PNG, including unselected attempts, is stored unchanged, with a copy and a registry record.

### Picture model

`image_gen`  Codex is available through the ChatGPT image service by subscription. V C2PA ours PNG recorded `softwareAgent: ChatGPT`version `gpt-image` no number: the model that now gives ChatGPTAnd you can't pick her. Subscription API images are not available.  2026-10-21 Testing: `image_generation` Tool Rejected With Code `subscription_sharing_unsupported_capability`. An explicit model, such as `gpt-image-2.5-sunburst`, requires a paid API key, which is a user decision.

Rules:
- `remaster.py import` record C2PA each PNG.
- One Asset is made on one model. If the C2PA record was changed in the middle of the asset, the work stops: we decide whether to finish it on a new one, and recalibrate the reviewer.

### Shooting

Couples filmed on Ryzen via `gq` asset script (`scripts/content/*.bench`). The pair have common conditions: one point and camera, ordinary FOV games, noon, NPC and effects hidden. The main detail is also taken close.

Asset cameras lie in `reports/content/remaster/<ассет>/cameras.json`: name, eye and target in centimeters of the world. `remaster.py bench <ассет>` script `scripts/content/<ассет>.bench`.

Running — `QUALITY_PILOT_TASK=gothic-ai/remaster-<ассет> scripts/content/capture-quality-pilot.sh`:
- `--prepare` assembling the engine on Ryzen in a shared `~/gothic-ai/remaster-engine` folder, one for all assets;
- `--scenario` puts the script and save the asset without reassembling the engine;
- `--capture original|<набор> <каталог>` shoot off.

Checking the images compares the set with its index: each record is replaced, none of its original is open;  `original` is empty.

Each reviewer’s picture is no larger than 2576 px on the long side and 4784 visual tokens (⌈w/28⌉·⌈h/28⌉). Signatures are text in the package, not over the frame.

### Limitations

- The reviewer catches violations of the list and structure well, and taste and "liveliness" evaluates worse. The last word is for the user.
- According to research, the judges of the neural network are weakest in style and material. Therefore, the code measurements (share of window, tone, joints) are in the package next to the pictures.
- Quarters, their mood, materials and rules with scope - in [chorinis](khorinis-art-bible.md). The design sheet refers to its rules by numbers. Before the confirmation by the user, the offer of the performer is checked by the staff of the assessor.

## Plan and log

**2026-12-18 — [Permanent Xardas project](world-storage-plan.md).** Rebuilt the base, remapped 64 external textures, restored a separate copy and checked manual edits, bridge edits, undo, redo, save, reopen and export. The migrated live scene matched the original apart from its session revision. The old project remains available for rollback.

**2026-12-18 — [Live Blender editing](#live-edits-with-codex).** Goal is to let the user direct and undo changes in the same scene. In Blender 5.3 on a copy under `.bench-out/world-editor/live-test/`, move a tree manually, reject the old revision, then move 3,205 rock vertices, shift a VOB and place a copy together. Undo restored the manual position. Redo restored the batch. Moving 86 selected fir vertices in Edit Mode kept the selection through undo and redo. Pause, duplicate ownership, outer boundary and overlapping vertex checks rejected the test commands.

**2026-12-18 — [Interactive world editor](#interactive-world-editor).** The goal was to move a whole fir, change rock height and place a static object from Blender without overwriting the Xardas preview. The initial local project is `.bench-out/world-editor/Xardas/world.blend`, based on `.bench-out/falls-audit/ingame/join/content`. The two Mac launchers are `~/.local/share/gothic-ai/world-tools/World-Editor.command` and `Play-Preview.command`. Opened two cells in Blender 5.3, protected a shared border vertex and checked clean exports there and in cell `1_-1`. A separate test moved 86 fir vertices, 294 rock vertices and one static object, and placed one copy. Jivat on Metal applied both object changes and completed the camera route in `.bench-out/world-editor/game/`. The starter project and the working installation contain none of those trial changes.

**2026-11-23 — task-selection.** The performer and reviewer are selected by what work they can perform and verify. The review still needs a clean package context, and the user makes the decisions on the gate.

- **2026-11-17.** Single `build` Receives Triangle Reconstruction from the `build-region`. Empty edits of `NEWWORLD/6_0` and `NEWWORLD/4_1` return 9 and 10 respectively discarded triangles and coincide with the baseline for the `compare --full`. [#1294](https://github.com/kaifaty/GothicAI/issues/1294)

**2026-11-16 — night-time Mac doarchivation NAS.**  `archive_nas.py` added: Cornered copies of source and tar of changed units, report, `status` and print plist. Installation of the agent and the first run on the present NAS is performed separately by the lead.

### Rework queue

 2026-10-21"user decision: Everything we’ve done before needs to be redesigned to a new piping line". These are `city-1`…`city-4` sets, quality pilots, home to the `house-1`/`house-2`, port hut `hut-1`…`hut-3` and market items. None of them are included in the work content. Common textures are made according to the original, even if it changes the accepted earlier: so the user answered the question about the roof and beam, common for the hut and house near the market.

Old sets no longer serve as a base: new ones are assembled on the basis of the original. Old sources, concepts and choices are not thrown away. If the former artifact passes the assembly line gate (reviewer and user), it remains. If it doesn’t work, it’s done again.

All 78 textures from [city-table](../data/content/city-materials.csv) are arranged according to assets. Shared use is taken from [block-census](../reports/content/2026-10-harbour-house/census.csv).

| # | Asset | Type | Textures | Locations | Previous state | Status |
|---|---|---|---|---|---|---|
| 1 | `city-roofs` | shared material | `ROOF_01`, `ROOF_04`, `ROOF_INSIDE_01` | `ROOF_01` — huts and houses of the port, houses by the market, lighthouse; `ROOF_04` — upper quarter, tavern, town hall, sheds of shops | `city-3` | enabled, set roofs-8 |
| 2 | `city-timber` | shared material | `WOODBEAM_02`, `WOODBEAM_03`, `WOOD_01`, `WOOD_ORNAMENT_01`, `WOOD_ORNAMENT_02` | beams and racks throughout the city, decks, canopies of shops and fishermen | `WOODBEAM_02` — `house-2`, other — `city-3` | enabled, set timber-7 |
| 3 | `harbour-hut` | building | `HAFEN_HOLZWAND_01`, `HAFEN_HOLZWAND_02`, `HAFEN_GIEBEL_01`, `WOODBEAM_01` | poor-blockage huts, lighthouse | `hut-1`…`hut-3`, pipeline-line | enabled, set hut-10 |
| 4 | `market-house` | building | `FACHWERKBASEMENT_CHAIN_01`, `_EMPTY_01`, `_WINDOW_01`, `WALL_03`, `WALL_04`, `WALL_05`, `WINDOW_03` | half-timber | `house-2` (`WALL_04`, `WALL_05` — `city-3`) | enabled, set market-15 |
| 5 | `harbour-quay` | quarter-quarter | `HAFENKAI_MAUER_01`, `HAFENKAI_BODEN_01`, `HAFENKAI_BODEN_TRANS_01`, `HAFENRANDSTEIN_01`, `HARBOUR_STAIRS_01`, `HARBOUR_STAIRS_03`, `HARBOUR_WOOD_IRON_01` | embankment, retaining wall, stairs, moorings | `city-3` | enabled, set quay-4 |
| 6 | `city-wall` | building | `MISC_STRONG_STONEWALL_01`, `_SIDE_01`, `_ENTRANCE_01`, `_BLOCKBORDER_01`, `_ROUNDBORDER_01`, `BROKENSTONE_01`, `STONEWALL_02` | city wall, gates of the upper quarter, sokoli | `city-3` | not started |
| 7 | `streets` | quarter-quarter | `PFLASTERSTEIN_01`, `PFLASTERSTEIN_BORDER_01`, `MISC_OLDSTONEPATH_01`, `MISC_OLDSTONEPATH_WAY_01`, `DIRTYGROUND_02`, `DIRTYGROUND_WEG_02`, `_WEG_03`, `_WEG_END_01`, `_WEG_TRANS_02` | streets, market square, courtyards | `city-3` | not started |
| 8 | `upper-house` | building | `RICH_WALL_01`, `RICH_WALL_HALF_01`, `RICH_WINDOW_01`, `RICH_BLACKWOOD_01` | upper-block house, Town Hall | `city-3` | not started |
| 9 | `interiors` | shared material | `BODENDIELEN_01`, `_02`, `_DRECK_01`, `INSIDEFLOOR_11`, `INSIDEWALL_11`, `_12`, `_13`, `DUNGEONFLOOR_02`, `_03`, `DUNGEONWALL_05`, `SHRINEFLOOR_01` | floors and walls inside houses, basements, canals | `city-3` | not started |
| 10 | `harbour-rigging` | setup | `ROPE_01`, `HARBOUR_ROPEWALL_01`, `_02`, `HARBOUR_CANON_01`, `HARBOUR_CANONHOLE`, `HARBOUR_WOODCRATE_01`, `_02` | tackles, guns, port boxes: nine visual objects - their models; the same textures on the Paladin ship (the Mesh of the World) remain the original | `city-3` | preservation checklist approved; in-game review — rejected |
| 11 | `greenery` | shared material | `IVY_BORDER_01`, `IVY_FULL_01`, `FLAG_01` | ivy on the walls, flags | `city-3` | not started |
| 12 | market-case | model-set | 21 visual market, boxes, barrel, chest, table, shop | market, port, houses | model Blender | models built to the pipeline; barrel on, set barrel-wear-metal0 |
| 13 | `harbour-roof-holes` | world-making |  `ROOF_01` failures through (piece `NEWWORLD/0_-1`, `scripts/content/world/roof_holes.py`), materials `OWN_ROOF_HOLE_SHADE`, `OWN_ROOF_HOLE_WALL` | port hut B037 (pilot) | lapse-paint `roofs-8` | enabled |
| 14 | `harbour-crane-deck` | world-making | edge of boards and flooring linings of faucets `HARBOUR_WOOD_IRON_01` (pieces `-2_-2`, `-2_-3`, `-2_-4`, `-1_-1`, `-1_0`, `scripts/content/world/crane_deck.py`) | four-street | flat-floor | started |
| 15 | `harbour-roof-edge` | world-making | end of gontins on eaves and steps of rows on gables `ROOF_01` (pieces `0_-1`, `0_0`, `scripts/content/world/roof_edge.py`) | port-hut B031, B035–B037 | edgeless, `roofs-8` | started |
| 16 | `harbour-stairs-kasern` | world-making | two marches on the 8 steps instead of the ramps `HARBOUR_STAIRS_01` (piece `0_0`, `scripts/content/world/harbour_stairs_kasern.py`) | port-to-barracks | ramp step-painted | enabled, set working-10 |
| 17 | `harbour-life` | supplementation layer | textless; model `OWN_HARBOUR_FISHBASKET_01`, `_BUCKET_01`, `_LAUNDRY_01` and visuals of the game and M3 layered `vobs.d/harbour-life.json` | fishermen, yard by the C crane, shipyard, poor quarter and alley by the wall (step M4 [plan](world-detail-plan.md#implementation-plan)) | — | started |
| 18 | `harbour-motion` | supplementation layer | without textures and models: effects and visuals of the game in the `vobs.d/harbour-motion.json` layer - `LIGHTSMOKE` smoke from roof failures over two burning hearths, two `OC_LOB_LIGHTER_HUGE3` braziers with fire, smoke and light |  `HAFEN04`, `HAFEN06`, road to the ship under Paladin camp; check the fabric of the ship and the banners (step M5 [plan](world-detail-plan.md#implementation-plan)) | — | started |
| 19 | `city-hearth` | setup | without textures in the city table; visuals `CAULDRON_OC`, `PAN_OC`, `FIREPLACE_GROUND`, `OC_FIREPLACE_V5`, `DT_FIREPLACE_V1`, `NW_MISC_FIREPLACE_01`, `STOVE_NW_CITY_01`, `NW_CITY_FIREPLACE_NORMAL_01`, `_LARGE_01`, `_LARGE_02`, `_LARGE_021`, `FIREPLACE_NW_LAMP_01` – their models | kitchens of houses, fires of the port and poor quarter, fireplaces, street lamps | — | concept approved |
| 20 | `city-roof-volume` | world-making | dips and edges of `ROOF_01` on all roofs of the city's shingle (pieces of `0_-2`, `0_-1`, `0_0`, `1_-1`, `1_0`, `scripts/content/world/city_roof_holes.py`, `city_roof_edge.py`), material `OWN_ROOF_HOLE_DARK` | port huts, brothel, port and city taverns, Matteo shop, houses by the market, warehouse | dips on B037 (`roofholes-2`), edge on B031, B035–B037 (M2), the rest is drawn | enabled, set working-10 |
| 21 | `city-furniture` | setup | without textures in the city table; visuals `CHAIR_NW_NORMAL_01`, `CHAIR_NW_EDEL_01`, `THRONE_NW_CITY_01`, `BEDHIGH_NW_NORMAL_01`, `_EDEL_01`, `_MASTER_01`, `NW_CITY_CUPBOARD_POOR_01`, `_RICH_01`, `_RICH_02`, `BOOK_NW_CITY_CUPBOARD_01`, `NW_CITY_TABLE_NORMAL_01`, `_RICH_02`, `BENCH_NW_CITY_02` – their models | port houses, lower town and upper quarter, barracks, farms | — | concept approved |
| 22 | `wall-torch-model` | setup | without textures in the city table;  `OW_MISC_WALL_TORCH_01` visual (textures `MOMEBRAZIER`, `OBJ_CITY_STREETLAMP_01` are common with braziers and lanterns and do not change) - their model with the heat of the burning part; flame — [note-up](../reports/content/remaster/wall-torch/README.md) | 145 places: Xardas Tower, temple in the lands of trolls, monastery, crypt, entrance "to the Red Lantern" (sample) | the model and fire are included in `working-18`: the sample "at the Red Lantern" and 23 torch of Xardas Tower; the rest of 121 place is original | enabled, set working-24 |

The Status column shows the latest gate the user approved and any later gates returned for changes. `remaster.py queue` derives this value from `asset.json`. The `remaster.py decide` command prints it after a decision. Update the row in the same change. The `test_queue_table_matches_the_gates` test checks the table against the gates. Rows without an asset directory must read “not started”. Use `remaster.py check <asset> --stage <stage>` to see what the next stage still requires, including reviewers.

Eleven textures (`BARREL_01`, three `DOOR`, `GITTERZAUN_01`, `TEMPLESTARROOF_01`, `HARBOUR_BLACKIRON_01`, three `FISHINGNET`, `HARBOUR_WOODENGATE_01`) – parts of objects. They go into the 2 stage model, not texture assets.

Procedure:
1. **`city-roofs` and `city-timber`.** They are carried by both pilot buildings, the reviewer found in them discrepancies with the original on the hut. The common material is a new kind of asset, so their save lists pass the gateway to the B1.
2. **`harbour-hut`** — next iteration of boards and pediment on new roof and beam.
3. **`market-house`** — included, set `market-15`: textures - edits of the original ([editing](#editing-the-original-texture)).
4. **Quarters and buildings by area:** `harbour-quay` (≈25 000 m²), `city-wall` (≈16 000 m²), `streets`, `upper-house`, `interiors`, `harbour-rigging`, `greenery`. The rules of the quarters are taken from [city-biblioth](khorinis-art-bible.md#rules-of-the-quarters).
5. **Market items.** The pipeline is expanded to models: the texture stage is replaced by the model in Blender and the baking of the atlas.

**2026-11-15 —  `working-20` working content: windows of the house near the market glow in the evening and go out with the lamps at home.** The user took a view of the frame sheets I accept, ("pour and, when asked") about inclusion, replied: Yes, turn on the "frame sheets".
- Part `market-16` — `market-15` with alpha ORM glow masks, `NW_CITY_WINDOW_03` and `NW_CITY_FACHWERKBASEMENT_WINDOW_01`,  `emissive` and `window` fields and `houses.d/market-house.json` (houses Zuris shop, stand down 23:00; hotel, 00:30): `window_glow.py part --from market-15 --set market-16`.
-  `compose working-20 working-19 market-16 --without market-15`: The new part takes the place of the old;  `working-19` sets differ in two ORM, `materials.json`, `composition.json` and home file.
-  `house-lights.bench` with Ryzen set coincided with pilot shooting. Detailed — [note](../reports/render-features/2026-11-15-night-interiors/README.md#incorporation-into-working-content).
- Not done: on Mac with this set, the game did not start; reviewer didn't look at the house.

**2026-11-18 — fire in Magic: Fire Arrow, 1 (Circle not included in the game).** User: "Let's now fire in magic" on [study](../reports/content/remaster/magic-fire/README.md): "Yes, start". Engine: its effect takes the place of the game effect by name (`replaces`) and puts its layers (`with`), the atlas plays once (`flipbook.once`), the tail of the fast projectile is born along the path. Arrow (`scripts/content/fire/magic_fire_set.py`): flame in the palm, in flight a bright head with a fiery tail, when hit by tongues, sparks and smoke clubs. Flights with original on Mac, night, market: in hand, side flight, shot from the front. The wall and day are not removed, the price is not measured; user view is not viewed.

**2026-11-18 — fire arrow, 2 (circle not included in the game).** The user did not accept the 1 circle: She has a plume "and like a normal flame ... and a usual, as in the original, plume ... It looks like some kind of visual bug.". [Discussion, research and design](../reports/content/remaster/magic-fire/firebolt-design.md): single-piece. According to the user, three concepts were generated via Codex, and A with coals "from the base was selected C". Flight reassembled: head, one flame along the way, coals; torch layers, comet glow and smoke removed. Engine: Share of `lean.along` – How much height does the flame card retain when viewed along it. According to the user's note about the start ("the flame is at the top ... the transition needs to be made smoother") - `lean.grow`: the arrow flame grows from the light on the palm of the hand behind 0,3 s the light of the hand. Favoured pairs with original on Mac, night, market. The hit, day and price are not removed; user view is not viewed.

**2026-11-18 — firearm: Heat and hit not (included in the game).** The marevo at the flame and in the wake of the user took the "words it turned out well". The hit is reassembled in one burst: flash, fire splashes, sparks, smoke, heat. Engine: the constant flame of the emitter, which came out of the cycle (arrow hit), goes out immediately, and does not test bench against the wall. Stands maintained: `scripts/bench/magic-firebolt.bench`, `magic-firebolt-hit.bench`. Getting into the creature, trail of soot, night and price not removed; the type of user hit is not viewed. [Note](../reports/content/remaster/magic-fire/firebolt-design.md).

**2026-11-18 — body fire, 1 (circle not included in the game).** The user received the arrow hitting the ("wall looks good. Cool,")about the fire on the body "said: It looks like normal, but as if it is quite outdated.". [Study](../reports/content/remaster/magic-fire/body-fire.md), three concepts via Codex, selected "A, wick". The effect of the original on the seven bones is replaced by tongues born on the grid of the body, with stages of flammation and attenuation, smoke, coals and heat. Engine: its shape effect `MESH` gets a body grid; A permanent flame outside the cycle lives on the keys of the ejection. Filmed on Mac in a tavern next to the original. Running, beast, night and price not removed; user view is not viewed.

**2026-11-18 — body fire, 2 (circle not included in the game).** The user looked at the runner and said, "Let’s finish it.". It was found that the fire was visible only by the rim along the contour of the body: sprites on the surface did not pass depth. Now they are drawn closer to the camera, carried behind the body, the wind on them is weaker; the burning light is given to the 4,5 m, which is extinguished with the flame (field `light` in the scorching light `particles.d`). Standing and running, day and night. The user said, I accept "it, and then I do.". Coaling, beast and price not made.

**2026-11-18 — fireball, 1 (circle not included in the game).** The assembly of the received arrow is larger: a round core in the hand, a flame body with a coma of reeds in flight, an explosion with one ejection with its light ([note](../reports/content/remaster/magic-fire/fireball.md)). Atlas explosion and no trace of burning; user did not look at the.

**2026-11-18 — fireball, 2 circle: explosion (atlas not included in the game).** According to the user "Yes, download" taken set Unity Labs (CC0): explosion `Explosion02HD` divided into fire and smoke (`explosion_atlas.py`) and played once by two particles, the ball in flight carries a looped `FireBall01`. The user said, I accept "it, and then I do.".

**2026-11-18 — large ball with charge, 1 (circle not included in the game).** A ball of core, looped fire and the tail of the reeds grows in five levels of charge, explosions - the same explosion from the satin, larger ([note](../reports/content/remaster/magic-fire/fireball.md)). What explosion the game puts on what level, not disassembled. User’s word: "OK, continue" – accepted.

**2026-11-18 — firestorm and pyrokinesis, 1 (circle not included in the game).** Both spells show the same fire: a large ball in hand with flashes of four levels, the flight of a fireball in 1,3 of its size explosion of the third level and the scattering of burning lumps in arcs, each has its own fire (trail text of the track is drawn by code). The source of the flight, on which the engine counts damage, is left as in the game ([note](../reports/content/remaster/magic-fire/storm.md)). User’s word: "I accept, further" – accepted.

**2026-11-19 — fire Rain, 1 (circle not included in the game).** The ball's looped fire bums fall from 10 m in a 10 m circle around the hero, each with a fire trail of about 5 m; where a lump hit the ground, flashes, sparks fly, a second and a half the grass burns and smoke rises. In the palm of his hand is the flame of an arrow, from it drops fire. Engine: a particle of its effect with the `land` field beats against the static geometry of the world and puts its effect there ([format](asset-migration.md#world-data)). Damage Circle, Duration and Dense – as in the Game ([note](../reports/content/remaster/magic-fire/rain.md)). Filmed pairs with the original on Mac, night, meadow by the tavern. Price for Ryzen while it rains: p95 frame 8,24 → 8,78 ms (+6,6 %). User’s word: "I accept, further" – accepted.

**2026-11-19 — fire bow, 1 (circle not included in the game).** The fire of the sword and armor is found only in debugging assistants scripts. The bow and arrow fire in our engine was not shown: the engine did not show any effect of the object. The effects of objects are back in the engine ([note](../reports/engine/2026-11-19-item-effects/README.md), PR 1617). The fire of the bow is replaced by its own: flames on the bow grid, like fire on the body, coals and its light 2 m ([weapon.md](../reports/content/remaster/magic-fire/weapon.md)). The " | game is" ours on Mac at night: on the ground, on the back, in the hand. Strung bow and arrows not removed; user view is not viewed.

**2026-11-20 — fire-arrow.** When asked "Should I put a sticking arrow down to the depth of the" material? the user replied: "Yes, fix the landing.". The engine puts the arrow with a point of the entry point: the 8 tree cm, the earth 15, the stone 2, the body 12 (PR 1640, [note](../reports/physics/2026-11-19-arrow-pin-depth/README.md)). Refilmed pairs "game | our": the fire of the stuck arrow is now visible, our burning on a pack near the ground ([weapon.md](../reports/content/remaster/magic-fire/weapon.md)). When asked "Do you accept landing and fire of a stuck arrow?" the user replied: "I accept, next" – accepted.

**2026-11-21 —  `working-39` working content: fire horn, its light and sparks of anvils.** When asked, Do "we include the fire of the horn, its light and its sparks of anvils in the working content? the" user replied: Yes, turn on the "fire of the horn.".
- Composition: `compose working-39 working-35 smithy-3`; part `smithy-3` — `particles.d/zz-smithy.json` from `smithy_set.py pack`. `working-38` (seedings of another session) the forge does not carry: the next working set is collected from `working-39`.
-  `check-particles` from `main` — 41 effect, no errors; the main copy game is reassembled from `main` (former build older PR 1688; saved as `Gothic2Notr.before-forge-light`) and filmed at night by the Harada mountain with working content: fire in coals, light pulses ([note](../reports/content/remaster/smithy-fire/README.md#incorporation-into-working-content-2026-11-21)).
- Not checked: other forges of the world and downloading with working content on Ryzen.

**2026-11-21 — hornlight, circle 1.** The user chose the next step to the horn light ("Light of the horn") and noticed on the frame of the circle 1: "It seems too high fire". The reason is the `PFX_FIRE` bone that the event fires: the mechs chase it at 12–57 cm above the floor, and our fire jumped with it. Engine editing (PR 1688): light at the animation effect, field `light.at`, `loop`, `colors`, key stroke world-clock `node`. Fire horn now stands on the fixed root of `BIP01 FPLACE`, languages are born in coals on 95 cm. Light from the bowl pulses in the beat of mecham, rolling yellow. Removed range options 320 and 240 see: "the game | our" at night and approach to the working horn ([note](../reports/content/remaster/smithy-fire/README.md#light-of-the-horn-circle-1-2026-11-21)). When asked "What light do we take: 240 cm or 320 cm?" the user replied: "240 cm" – the range of 240 cm.

**2026-11-20 — fire of the horn and sparks of anvils, circle 1 (not included in the game).** When asked "Where do we start the fire of" creatures? the user replied: The "horn and the anvil.". Horn (`scripts/content/fire/smithy_set.py`, `FIRE_HOT` entry): low tongues and even flames in the middle of a stone bowl, smoldering embers, sparks and thin smoke; birth is in the rhythm of mecham. Anvil (`ANVIL_SPARKS`): near 8 orange scales scales on impact, fall and fade on the floor. The horn has no light of its own: the engine puts the effect light at the emitter point inside the box and does not repeat the keys. The fire of the horn in our engine lived 1 s; editing the life of looped effects of animation — PR 1666. " | Ours" pairs filmed on Mac at night and noon ([note](../reports/content/remaster/smithy-fire/README.md)). When asked "Do you take fire from the horn and sparks from the anvil?" the user replied: "Yes" – accepted.

**2026-11-19 — fire arrows, 1 (circle not included in the game).** The arrow has an effect in flight and after hitting (PR 1624). Arrow fire replaced by its own. The game burns the whole pole, our flame is on the pack behind the tip: in flight pressed back, at a fixed arrow stands ([weapon.md](../reports/content/remaster/magic-fire/weapon.md)). Couples " | Our Game" filmed on Mac at night: on the ground, in hand, flight, stuck. The stuck arrow of fire is not visible: the engine lands an arrow on 71 cm from 94, and the stake goes into the ground. Depth of landing – a separate task of the engine; user view is not viewed.

**2026-11-20 — working content `working-35`: bread on arable land, rye stems.** User by frame of all fields: "Yes, turn on".
- Composition: `compose working-35 working-34 crop-fields-1`. Part `crop-fields-1` – seedings of the `crop-field-15` set without a copy of the working content: 8 materials, 214 mesh, `vobs.d/crop-field.json` layer and rye patches `grass.d/crop-field.json` ([note](../reports/content/2026-11-19-crop-fields/stalk.md#incorporation-into-working-content-2026-11-20)). From the shot `crop-field-15` set differs only `composition.json` and licenses `working-34`.
- `compose` now carries the patches of grass `worlds/<МИР>/grass.d/*.json`; the land of arable land received its file of normals instead of the common meadow.
- Checks: the game in the main copy reassembled from `main` (former build was from 18 November, older than the stem code; saved alongside `Gothic2Notr.before-rye-stalks`) and running with working content on the Onara field on Mac: layer `crop-field.json` applied (added=12710, removed=73), no records, rye is worth stems.
- Unchecked: Other fields and downloading the world with working content on Ryzen; step A crops (woofers, sheaves, weeds) the user did not take separately, he entered with rye.

**2026-11-18 —  `working-34` working content: wind on fire, smoke from flames, your own torch fire in your hand.** When asked "Clean the parts and turn the wind, smoke and torch in your hand into the game?" the user replied: Yes, turn "on the torch.".
- Composition: `compose working-34 working-33 torch-model-13 campfire-10 brazier-6 hearth-5 torch-haze-2 fire-worlds-7 --without torch-model-12 --without campfire-9 --without brazier-5 --without hearth-4 --without torch-haze-1 --without fire-worlds-3`. From `working-33` the set is distinguished by five effect files (`wind`, `plume`)new `particles.d/wall-torch-hand.json` woody `ITLSTORCHBURNING`;  `wind-view-5` is the same as `composition.json` and the order of records `materials.json`.
- Tests: 33 effect, 27 layers and three trees pass `content-convert`. The game in the main copy is reassembled from `main` (fields `lean`, `inherit`, `wind`, `plume`), launched with working content at night in the port: layers are applied, no failures, the fire flame is tilted, smoke goes from its tip down the wind.
- The game from `main` re-imported the base to Mac (base format changed): the first launch took about four minutes.
- Unchecked: Day, torch in hand and wall torch with new smoke; price Ryzen. The proportion of wind 0,5 and the smoke density × 1,7 are my numbers; the user called the torch in his hand "already looks quite good. I think we can bring it later".

**2026-11-18 — smoke comes out of the tilted flame not (included in the game).** User on the clip of the wind: "Overall good, but you need to refine the smoke to better follow the flame, because now it is not fully correctly emanating from the fire". The reason: smoke was born over a direct flame and the first seconds went up, and the flame in the wind tilted. Now smoke, sparks and haze of fire, brazier and torch are born along the slope and with the speed of the flame wind (field `plume`). Three circles: with full wind, the smoke was ripped and stretched to invisibility - everything over the fire takes a share of the wind of the flame 0,5; fire smoke was lost in the background of night - the smoke of street lights is denser 1,7 times at birth. Filmed on Mac: fire and brazier in the port. User view not viewed.

**2026-11-17 — fire wind not (included in the game).** User on flames in motion: It "already looks quite good. I think we can bring it later,"then I chose the "Wind and sparks".  4–5 [research](../reports/content/remaster/fire-worlds/moving-flame.md) steps: fire, brazier, hearth and torch effects received a `wind` (`scripts/content/fire/fire_wind.py`) field - flames tilt in the wind of the world, tongues, sparks, smoke and haze blows away; there's no wind under the roof. The wind fraction of the 0,5 flame is my number, the user didn't watch it. Couples with and without wind on Mac (bonfire and brazier in the port, hearth in the house). Step 6 (light behind the inclined flame) was not done: the lamp shift about 15 cm at a range of meters. Parts of the working content are not reassembled.

**2026-11-17 — flame of the torch in the hand in motion (not included in the game).** User on first sample: "No, in motion the fire now looks bad. Also, it's poorly tied to the torch itself," then on [study](../reports/content/remaster/fire-worlds/moving-flame.md): "Yes, start". Steps of the 1–3 method are taken: the flame cards of the torch in the hand are tilted against the movement (`lean`), the tongues take the 0,75 path of the hand (`inherit`), the set `fire-worlds-7`. Fun with the original on Mac: step, running with a stop, running from the back. User view not accepted or rejected; the wind of the world, sparks and light (4–6 steps) not made.

**2026-11-17 — your torch fire in your hand (not included in the game).** User: "Yes, the torch in the hand". His `ITLSTORCHBURNING` tree with wall torch fire, part `fire-worlds-5`; engine: `up_cm` at the wood records and constant flame behind the emitter. Filmed on Mac standing and running, clip of couples sent; the light of our torch is darker and redder than the original ([note](../reports/content/remaster/fire-worlds/README.md#torch-in-hand)).

**2026-11-17 —  `working-33`: The Fire of All Four Worlds.** User on couples clips: "Yes, turn on".
- Composition: `working-32` and part of `fire-worlds-3` (17 layers of four worlds, tree `FIRETREE_MEDIUM`).
- Checks: the set coincides with the removed `all-view-3`; 27 two trees, layers, and 30 effects pass through `content-convert`. The game in the main copy is reassembled from `main` (to edit the `effect` layer), launched with working content in the Valley of the Mines the layers were applied (`fire-rest.json` added=675, removed=49, lit=16,a substitute 74), no failure layers.
- The price of Ryzen is not measured (user’s word: No "need to measure separately").

**2026-11-17 — all the fires of the worlds (not included in the game).** User: Let's "make sure we can replace all the old a's, use places for fire". Yarkendar (169 wall torches, 22 fire, 19 roast, 18 candles) dragon Island (81 torch, 8 bonfires, 31 oroji and other fires 7 candles), remains of the main world (2 torch with tied objects, 50 glare of chandeliers) and Valleys (2 torch, horns); piece `fire-worlds-3`. In the worlds of the original remained the smoldering of coals and 5 smokes; the torch in the hand and the fire spells are not made ([note](../reports/content/remaster/fire-worlds/README.md)).

**2026-11-17 — mine Valley Fire not (included in the game).** User: Okay, "let's take the mine valley". 19 wall torches, 7 fires, 71 torch and 35 roast lights, `FIRETREE_MEDIUM` wood lights on poles;  `fire-oldworld-3` set of main world effects, script `scripts/content/fire/world_fire_set.py`. 73 the layer could not remove the fire (triggers and effects with a lamp) - the engine received an edit of the layer `effect`. Filmed on Mac in seven locations, clip of couples sent; the fire is not removed; it starts with the extinguished ([note](../reports/content/remaster/fire-worlds/README.md)).

**2026-11-17 —  `working-32` working content: its own lights, small lights and remaining smoke.** User on the couples clip: "Yes, turn on".
- Composition: `compose working-32 working-31 fire-rest-2`. From the taken `rest-view-2` different `composition.json`.
- Check: All layers, `FIRETREE_LAMP.json` tree and 30 effects pass `content-convert`; the game from the main copy is launched with a set, layer `fire-rest.json` applied (added=105, removed=53, lit=8), the lantern in the square burns with a new flame. The frame differs from the 980 pixels from the 1,92 million in the flames of the lights: their fire sets MOB, the phase of the flame from start to launch does not repeat.
- Not done: Ryzen, price 43 lights, view during the day, fire smoke not removed ([note](../reports/content/remaster/fire-rest/README.md)).

**2026-11-17 — main World Fire not included (in the game).** User: "The rest of the fire". 43 street lamps (its own `FIRETREE_LAMP`), 10 small lights (bowls, bonfires on the ground, orc foci, squirt) and 35 remaining smokes, a set of smokes `fire-rest-2`; effects - torch and brazier. Shot on Mac, clip of couples sent ([note](../reports/content/remaster/fire-rest/README.md)).

**2026-11-17 —  `working-31` working content: its candle flame and chandelier-pentagram.** User on Xardas Tower couples clip: Yes, "turn on".
- Composition: `compose working-31 working-30 candle-2`. From the taken `candle-view-2` different `composition.json`.
- Testing: All layers and 30 effects pass `content-convert`; the game from the main copy is launched with a set, layer `candle.json` applied (added=213, removed=213), the frame of the candle coincided with the frame of the clip byte.
- Not made: Ryzen, price, candles outside the tower, view with 8–10 m ([note](../reports/content/remaster/candle/README.md)).

**2026-11-17 — flame on candles and pentagram chandeliers not (included in the game).** User: We don’t "have all the fire sources changed to new ones. The candles in Xardos Tower are still old". 154 candles and 59 bowls of the main world: flat picture of the original replaced by a laminar flame on the wick, set `candle-2`, filmed on Mac in the tower, clip of the pair sent ([note](../reports/content/remaster/candle/README.md)).

**2026-11-17 —  `working-30` working content: mares at torches, roasts and foci.** User on clip of couples "without marsh | with marsh:"Yes, turn on".
- Composition: `compose working-30 working-29 brazier-5 hearth-4 torch-haze-1 --without brazier-4 --without hearth-3`. From `working-29` differs only in the effects and layers of brazier and hearth and a new part of `torch-haze-1` (143 emitter); from the removed `haze-view-3` - only an expensive meadow from `working-29`.
- Testing: All layers and 28 effects pass `content-convert`; the game from the main copy is launched with a set, layer `torch-haze.json` applied (added=143), there is a hare at the torch in the frame.
- Not done: on Ryzen set is not removed, the price of the torch marsh is not measured ([note](../reports/render-features/2026-11-16-heat-haze/README.md)).

**2026-11-17 —  `working-29` working content: the road through the meadow with your own material.** The user took the view of the road on the ("clips I accept") and about inclusion at the price above the fence "said: Let's let it smolt, and then we will optimize.".
- Composition: `compose working-29 working-28 meadow-road-part-1 --without meadow-ground-part-1`. Part is the same six `materials.json` records as the meadow land, from the `meadow-road-1` (`ground.border` for `NW_NATURE_WALDBODEN_03`, `track` at five textures of the road) and 27 maps: layers of meadow, crust and loose ground of the road, three maps of tape per texture. From `working-28` set differs `materials.json`, `composition.json` and 21 new card; the remaining 293 files match bytes to bytes.
- `compose` transfers `ground.border` and `track` (`crust`, `loose`, `ribbon` with channels `tint`, `normal`, `mask`); he had previously known only `ground.sward`, `ground.earth`, and `fringe`.
- Records are valid only in the assembly with the track material (PR #1424): launcher game on Mac rearranged `main` beforehand `enable`. Check: `landscape-meadow-road.bench` on Mac with set enabled - track material drawn on Metal, no map errors in the journal ([staff](../reports/engine/2026-11-15-meadow-road/README.md#in-working-content)).
- Not done: price with trace above the fence 1,5 ms (debt #1480), post-merger view with `main` on Ryzen never-removed.

**2026-11-17 —  `working-28` working content: smoke of fires and roasted with a thin gray stream, without the smoke of the original under the fire.** When asked "Include a set with new smoke and no original smoke in the" game? the user replied: Yes, "turn it on.".
- Composition: `compose working-28 working-27 campfire-9 brazier-4 --without campfire-7 --without brazier-3`; the `smoke-view-5` set is the same as the `composition.json`.
- Verification: Layers and 25 effects set pass `check-vob-layer` and `check-particles`; the game from the main copy is launched with the set turned on - eight layers were used, at the fires of 88 removals, only a new jet remains above the fire.
- Not done: Ryzen (Vulkan, trace) not removed; the soot of torches, the stream of smoke of hearths and the smoke of the port huts did not change; during the day, the new smoke of the fire is barely visible - the density was not selected.

**2026-11-16 — the smoke of the original was left under the fire; removed (not included in the game).** The user circled the clip a column of lumps over the fire: at "the main hearth you have not yet removed a bad piece of smoke.". `FIRE_SMOKE` the original is a daughter object of `FIRE_HOT`, and the layer leaves the daughters of the distant object in place: the smoke of the original burned under the 42 bonfires in all sets of the fire, including the included ones. `campfire-9` cleans it up with his number; stripped Mac kit `smoke-view-5`. [Note](../reports/content/remaster/campfire/README.md).

**2026-11-16 — fire smoke and fried with a thin gray stream not (included in the game).** User on smoke after rolling: "Smoke still looks very creepy"; the second round of the fire: There "are two smokes. At the same time, the new normal and the old shitty". The second smoke was the braziers next to the fire: they had the smoke of the first circle, lumps. Fire and brazier smoke is the gray color of the particle instead of white, alpha 46 and 38 instead of 150 and 110, 11 and 9 particles per second instead of 4 and 3, starting at the top of the flame (`campfire-8`, `brazier-4`; effigy). Shot on Mac by set `smoke-view-4`. The torch digging, the stream of smoke from the hearths and the smoke of the port huts did not change. [Note](../reports/content/remaster/smoke/README.md).

**2026-11-16 —  `working-27` working content: a haze over the fire.** User on the clip of the couple "without a marsh | with a"marsh: "Yes, turn on".
- Composition: `compose working-27 working-26 campfire-7 --without campfire-5`; from `working-26` set differs layer and effects of the fire (the effect of `OWN_CAMP_HAZE` and its emitter at each campfire) and `composition.json`, with the removed set of `haze-view-2` coincides with the `composition.json`. The game in the main copy is reassembled from `main` with a mare passage: the previous `haze` field assembly does not know.
- Verification: the layer and 25 effects set pass `check-vob-layer` and `check-particles`; video shot on Mac by a set of the same composition.
- Not made: the hare is only at the fires - at the torches, the roasting and the hearths it is not;  Ryzen (Vulkan, trace) not removed, pass price not measured; the game from the main copy with the set did not start. New fire smoke (`campfire-8`) is not included in the set: there is no verdict on it. [Note](../reports/render-features/2026-11-16-heat-haze/README.md).

**2026-11-16 —  `working-26`: the city's fires with their own flames.** When asked "Include hearths in the game?" the user replied: Yes, turn "on the game.".
- Composition: `compose working-26 working-25 hearth-3`; from `working-25` set differs layer and effects of foci and `composition.json`, with the removed set `hearth-view-3` coincides with `composition.json`. Collected by a branch picker `claude/meadow-ground-working`.
- Verification: layers and 24 of the effect set pass `check-vob-layer` and `check-particles`; clip of pairs with the original shot on Mac set of the same composition.
- Not done: Ryzen not filmed - 46 light of new lamps in dark rooms not appreciated; smoke over the roofs outside not checked; the price of fires, fires and fires is not measured; the game with the set after the inclusion was not started.

**2026-11-16 — fire in the town not (included in the game).** User: "Heads and stoves". 55 the 46 fireplaces of the main world receive three flames of the torch atlas, tongues, sparks and a stream of smoke under the hood; each fireplace has its own flickering lamp in the (original, the hearth does not illuminate the room).  `hearth-3` set, shot on Mac paired with original — [note](../reports/content/remaster/hearth/README.md).

**2026-11-16 —  `working-25` working content: braziers with their flame.** When asked "Include braziers in the game?" the user replied: Yes, turn on "the roasters.".
- Composition: `compose working-25 working-24 brazier-3`; from `working-24` set differs layer and effects of roasters and `composition.json`, with the removed set `brazier-view-3` coincides with `composition.json`. Collected by a branch picker `claude/meadow-ground-working`.
- Verification: Layers and 19 effects set pass `check-vob-layer` and `check-particles`; clip of pairs with the original shot on Mac set of the same composition.
- Not done: not filmed on Ryzen; the price of fires and fires is not measured; the light in the temple next to the original static lamps was not measured separately; the game with the set after the inclusion was not started.

**2026-11-16 — fire on the braziers (not included in the game).** User: "Yes, roasters". 42 main World braziers (`OC_LOB_LIGHTER_HUGE3`) get three flames of torch atlas, tongues, sparks, fine smoke and their flickering lamp; temple's glitter sprite removed.  `brazier-3` set, shot on Mac paired with original — [note](../reports/content/remaster/brazier/README.md).

**2026-11-16 —  `working-24` working content: fires with their own flames and smoke from the simulation.** When asked "Include fires and new smoke in the game? the user" replied: Yes, turn on the fires and "smoke in the game.".
- Composition: `compose working-24 working-23 smoke-1 motion-7 torch-model-12 campfire-5 --without motion-5 --without torch-model-11`. From `working-23`, the set differs in layer and fire effects, smoke effects of huts and torch soot, two smoke atlases instead of sprite `own-hut-smoke`, `materials.json` and `composition.json`; the `smoke-view-2` set is the same as the `composition.json`.  `main` collector still losing meadow textures, set assembled by branch picker `claude/meadow-ground-working`.
- Verification: Layers and 14 effects set pass `check-vob-layer` and `check-particles`; videos and footage shot on Mac with the same cast.
- Not done: Ryzen (tracement, GI) not removed; fire price unmeasured; the verdict in appearance (gate B3) There are no bonfires, soot and smoke in the huts, except for the "Yes, roll" video of the smoke of the fire.  `harbour-motion` has no entry gates: its status in the queue is "beginned".

**2026-11-16 — soft shaking of the torch lamp not (included in the game); darkness under the torch is not resolved.** The `sway_hz` layer field in the engine; the torch lamp swings at 0,6 cm at 1,5 Hz (`torch-model-11`, filmed on Ryzen). Light rise above the head darkness under the torch did not remove - selection stopped, the cause and methods of the [note](../reports/content/remaster/wall-torch-model/README.md).

**2026-11-16 — smoke from the simulation rolled onto the torch and port huts (not included in the game).** User on the test at the stake: "Yes, roll out". Smoke atlases - the common part `smoke-1` (`scripts/content/fire/smoke_set.py`); soot torch – `torch-model-12`, smoke port huts – `motion-7` with the same color and density on the frames, fire — `campfire-5`. [Note](../reports/content/remaster/smoke/README.md).

**2026-11-16 — smoke from simulation, first sample at the stake (not included in the game).** User on fire smoke: It "looks like it's outdated,"then Yes, "download, let's make modern smoke.". The club plays the 64 frame of the finished simulation (Unity Labs WispySmoke, CC0) instead of one stretched picture; engine already did (`flipbook`). [Note](../reports/content/remaster/smoke/README.md), `scripts/content/fire/smoke_atlas.py`, setup `campfire-4`.

**2026-11-16 — the flame of the torch spreads to the rest of the fire; the first is a fire (not included in the game).** User: Let’s "roll flame technology on all items in the game,"about models – "Only flames". Fire Census of the Four Worlds and Fires – in [note](../reports/content/remaster/campfire/README.md): 45, the main world fires receive six flames from the torch atlas, sparks, smoke and a flicker and swing lamp (`scripts/content/fire/campfire_set.py`, set `campfire-3`).  MOB fire (street lights, mine valley lights) layer is not enough - you need to edit the engine.

**2026-11-16 —  `working-23` working content: light of torch gently sways.** When asked "Choice the game from main and enable soft shadow swaying? the" user replied: Yes, turn "on the game.". Composition: `compose working-23 working-22 torch-model-11 --without torch-model-10` (Assembler from the PR 1426); from `working-22` set differs three layers of torch (`sway_hz` 1,5, swing 0,6 cm, light in 22 cm above the head). The game in the main copy reassembled from `main` with editing PR 1450. On the darkness under the torch user: I "have no goal in itself to make the absence of shadows. The shadow looks, in principle, kind of good" - the shadow remains, only the question of its strength on Mac is open, where there is no reflected light.

**2026-11-16 —  `working-22` working content: the torch lamp does not shake.** When asked Is "it possible to turn on the still shadow option now while I’m shaking softly? the user" replied: Yes, turn on the still "shadow option.". Composition: `compose working-22 working-21 torch-model-10 --without torch-model-9` (Assembler from the PR 1426); from `working-21`, the set differs by three layers of torch. Intermediate measure: soft shaking of the shadow and darkness under the torch are open.

**2026-11-15 — island is taken and measured Ryzen; the torch lamp no longer shakes not (included in the game).** Nine species old and new set: the layer is applied, the temple is darker at 18–57 % and reddish. Price in the temple, place `temple`: 7,87 → 7,94 ms, in "the noise". User about the shadow: "the shadow under the torch twitches and twitches very unnaturally,"under the torch somehow very dark". In the `torch-model-10` layers removed the jitter of the lamp position; soft trembling and darkness under the torch - open. [Note](../reports/content/remaster/wall-torch-model/README.md).

**2026-11-15 —  `working-21` Work Content: Your Torch on the Rest of the Island.** When asked "Include new torches across the island in the game’s workable" content? the user replied: "Yes, turn on.".
- Composition: `compose working-21 working-20 torch-model-9 --without torch-model-8`;  `working-20` is different from a single file `wall-torch-khorinis.json`.  `main` collector loses textures of meadow layers (`ground.sward`, `ground.earth`); the set is assembled by an assembler from an open [PR 1426](https://github.com/kaifaty/GothicAI/pull/1426), where it is fixed.
- In the game, the layer is not removed or measured; judgment in appearance (B3) no.

**2026-11-15 — the layer of its torch for the rest of the island is not included in the game.** When asked "Shall I take the" roll? the user replied, Yes, "come on.)". `wall_torch_set.py places`  `wall-torch-khorinis.json`: 119 from 121 of the remaining torch `NEWWORLD`; part of `torch-model-9` = `torch-model-8` and this layer.
-  48 temple torches in the troll lands light - static lamp `FIRE_STAT`: it moves into the flames like its torch lamp. Two torches remain original: the layer cannot remove the fire under which other objects hang in the base.
- Checking is offline only (`check-vob-layer`, `check-particles`). Shooting and metering the price: "Let’s not check for mac now and just go to jail". Work content is old, `working-18`; inclusion – a single word of the user. [Note](../reports/content/remaster/wall-torch-model/README.md).

**2026-11-15 —  `working-19` working content: land of the meadow.** The user took the meadow of the pilot of the landscape on the ("clips I accept").
- Composition: `compose working-19 working-18 meadow-ground-part-1`. Part - six `materials.json` (`grass` and `ground` for `NW_NATURE_WALDBODEN_03`, `verge` for five road textures) and six layer maps `meadow_sward`, `meadow_earth`; there are no models and edits of the world in it. The remaining 278 files are the same as `working-18` bytes per byte.
- `compose` transfers maps of the recording layers (`ground.sward`, `ground.earth`, `fringe`), previously - only its own `albedo`, `normal`, `orm`.
- The record is only valid in the assembly with the meadow land (PR #1376):: The older game would have read them as cards-free materials.  Mac launcher game reassembled from `main` before `enable`; grassland Mac — [acceptance](../reports/engine/2026-11-14-meadow-ground/README.md#reception-and-work-content).

**2026-11-14 —  `working-18` working content: its own model of torch in Xardas Tower, price measured.** User: Let's "turn on Sardas's tower and measure performance". Separate verdict in appearance (gate B3) still not.
- The layer of the place writes `wall_torch_set.py places` by `scene.json` base: 23 torch towers get model on site, 69 fire objects of the original go away (flame, sparks, halo), rises 161 emitter of its fire. Its 20 torch lamp moves into flames and follows its signal; three torches without their lamps added range light to the flame 200.
- Composition: `compose working-18 working-15 torch-model-8`;  `working-17` is different from a single file `wall-torch-xardas.json`.
- Game on Mac with default content and `main`: `added=164 removed=69 lit=20 visual=23`, new game and old save.
- Price, `xardas` test bench, A B B A  Ryzen with RTX 3080 (1728 × 1117, render 100 %) median frame 8,20 → 8,34 ms (+0,14 ms +1,7 %), p95 +1,3 %, verdict test bench in "the noise"; sign one in all four types.  Mac M1 Pro (75 render %) difference in median frame from −0,06 up to +0,22 ms at 10–12 ms, within the spread of runs. Tables — [assesse](../reports/content/remaster/wall-torch-model/README.md#cost).
- Color of light: the lamps of the tower bear the color of the sample (230, 84, 15) instead of the yellow-orange original, the wall at the torch became redder and darker. When asked whether to leave it or return the color of the original, the user replied: "Leave the redhead.".
- Not done: temple, monastery and crypt not removed and measured; reviewer didn't look at the tower.

**2026-11-14 —  `working-17`: its own model of the torch "at the Red Lantern".** When asked "Include a new torch in the game?" on the final sheets and clips of the `torch-model-7` set, the user replied: Yes, "turn it into the game.". Separate verdict in appearance (gate B3) he didn't give; reviewer's summary R3 rejected "by two" properties of the frame ([assesse](../reports/content/remaster/wall-torch-model/README.md#whats-not-done-and-not-verified)).
- `working-17` = `working-15` plus a portion of `torch-model-7` (`compose working-17 working-15 torch-model-7`): a portion takes the place of `torch-fire-1` of the `working-16`. Isa 272 file `working-15` 269 moved without change `composition.json`, `materials.json` and `meshes.json` are supplemented seven torch files added: model, three maps of its atlas, flame atlas, effects and layer.
- The set matches the `torch-model-view-7` byte taken in byte, except for the name in `composition.json`. `check-particles` (8 effects) and the `check-vob-layer` of the three layers passed.
- Game on Mac with default content and `main` (`9717d2c3b`) binary, new game and old save: three layers applied, `added=7 removed=2 lit=1 visual=1` torch, save booted. The brightness range in the flame frame in front of 86,7 and with 3 m 80,3 are the same numbers as the sample taken; with the old 84,7 preservation and 82,4.
- We need a binary `main` from 14.11.2026: the older one does not know the layer edits `visual` and `offset_cm`, by strict field check misses the file layer of the torch as a whole, and in place remains the original torch with the fire of the original.

**2026-11-14 — red Lantern torch "model: sample,"not included in the working content.** User: Fire accepted and torch "itself 2002 torch of the year". Asset [`wall-torch-model`](../reports/content/remaster/wall-torch-model/README.md): from three concepts of the burning part, the user chose the winding.
- Model – a piece item in Blender by measuring the mesh of the original, 2676 triangles; his atlas of three materials, the heat of the winding - mask in alpha ORM and `"emissive"`.
- The layer changes the model of the base mix in place (`visual`) and puts the light of the base lamp into the flame (`offset_cm`): the torch lamp hangs under its mesh, and the layer does not allow to remove the mesh.
- Part of `torch-model-7` takes the place of `torch-fire-1`: a set for shooting — `compose torch-model-view-7 working-15 torch-model-7`. Offline checks were held, in the game on Mac layer was applied with `visual=1`.
- Reviewer R1 rejected the species list for tilt and tone; in the model, they're taken from measurement ([default 5f](remaster-defaults.md)). Blind reviewer R3 pairs in the game: the save list is made, according to the rule of frame properties - rejected in the day from (afar you can not see the fire on the sides of the winding and the truncheon fibers). The view awaited the user's decision; inclusion - entry above.

**2026-11-13 —  `working-16` working content: the torch "fire at the Red Lantern".** The user took the form of a flame on a illuminated wall ([torch, step 3in](../reports/content/remaster/wall-torch/README.md#done)) and, when asked about the next step, replied: "Paragraph 9: in game". `working-16` = `working-15` plus a portion of `torch-fire-1` (`scripts/content/fire/torch_fire_content.py --set torch-fire-1`): its `particles.d/wall-torch-fire.json` effects, `vobs.d/wall-torch-fire.json` layer and flame atlas `OWN_TORCH_FLAME`. The texture of the soot `OWN_HUT_SMOKE` takes part from the `motion-5`.
- `building_set.py compose` part-time composite: `compose working-16 working-15 torch-fire-1`.  `working-15` files are transferred bytes to bytes along with collision and fragment caches, in `composition.json` parts are written under their own names. Previously, the set of "former plus part" was collected from all parts anew, and the caches were transferred by hand.
- Briefing 272 file `working-15` 270 moved without change `composition.json` and `materials.json` added, three torch files added; `check-particles` and the three-layer `check-vob-layer` went through;  Mac working content after `enable working-16` matches set by byte.
- In the game on Mac, the content default, old saving: three layers were applied, the `lit=1` torch, the number of clips is the same as the sample.
- A game binary older than 13.11.2026 doesn’t know the `hdr` and `light` fields: he skips torch files, the torch remains the same, the rest of the content works.

**2026-10-22 — port hut: relief and shadows, `working-4`.** According to the user's comments to `hut-8` ("boards, they seem to be flat"; the bottom board above the opening "became some other") collected `hut-10`: relief of boards in the model (inclination of 9° and 7,5° normals against 5°), pediment moss without condensing down the square, olive shadows, like the original ([ 9b defaults and 9c](remaster-defaults.md)). Filmed on Mac in the morning, noon and evening (`harbour-hut-morning.bench`, `harbour-hut-evening.bench`): Ryzen was busy. User: Yes, "come on". Workable content - `working-4` = `roofs-8` + `timber-7` + `barrel-wear-metal0` + `hut-10`,  Mac and personal installation Ryzen.

**2026-10-24 — house by Market: Editing the Original, `working-5`.** The user considered both procedural and drawn whitewash artificial and "soapy" next to the original. Study ([report](../reports/Реалистичные%20ИИ%20текстуры%20для%20игр.md)) finds that the best HD modes give AI the original texture itself; the user has allowed it 2026-10-23. Comparing:
- squared-up (`market-11`, `market-12`);
-  CC0 Poly Haven scans on top of the image (`market-13a`…`13c`);
- editing (`market-14`, `market-15`).

Winners of the original: all seven `market-15` textures – `image_gen` edits collected `edit_texture.py`. Reviewer R3:
- **facade** — PASS both-order;
- **cap-window** — PASS both orders (y `market-14`);
- **chain-base** — in the second order, the refusal only on default 9e, which the reviewer found from the original.

Moss by the ground after editing - 11,6% vs. 13% from the original. Footage in the oblique sun in 8:00 and 18:00 (`market-house-morning.bench`, `market-house-evening.bench`) give a relief comparable to the original. User: "Adopted". Working content on Mac — `working-5` = `roofs-8` + `timber-7` + `barrel-wear-metal0` + `hut-10` + `market-15`.

**2026-11-05 — fragments barrels and crates, `working-11`.** The same gap as the furniture collision (#940): `.fracture` for GLB no port was built, and `FractureMesh` they have been shut down by destruction (`fracture: disabled for loaded mesh replacement "NW_HARBOUR_BARREL_01.MRM"`same for `NW_HARBOUR_CRATE_01`).  [`own-content-fracture`](../scripts/bench/README.md) test bench on Ryzen with a copy of Mac working content before editing broke off at the production: `needs intact cache-backed native prop`. Done:
- `scripts/fracture.sh content` for `working-11`: barrel and box - by 12 parts, the volume of parts to the shell 1,000000063 and 1,000000026. `enable working-11` repeated, working Mac content matches the set by byte.
- `enable` fails if your GLB from `destructible-vobs.csv` does not have fresh `.fracture` (version 2, and the size of CRC32 GLB), and is called `scripts/fracture.sh content <набор>`. If both caches are missing, call both teams. Step inscribed in stage 7.
- Stand with working content: barrel and box break with two sword strikes on 12 parts, in the census our GLB (`opens=1`).

The fragments are almost not scattered: through 2 after the breakdown, they moved no further than 9 cm at the barrel and 12 cm at the box. Originals on the same test bench - up to 120 cm. The thing settles in the cracks and stays standing. The reason is friction. `PhysicMeshShape::friction` averages friction of the mixing without weights, and thin iron hoops (`METAL`, 1,1) together with the tree (`WOOD`, 0,4) give the body and all its fragments 0,75. Experience with copies where iron is marked with wood and re-cut: up to 131 cm, as in the original. Editing the engine is a separate task; object-view unchanged.

**2026-11-05 — collision of his furniture, `working-11` (#940).** Set Omni included in appearance (#874, #877), A cache of convex parts for its GLB was not built. Therefore, `furniture_parts` gave the tables and the city closet one shell: nothing stood under the countertop, nothing fell on the counter of the cabinet. Done:
- `scripts/convex-parts.sh content` for `working-11`. Tables `NW_CITY_TABLE_NORMAL_01` and `_RICH_02` - on 16 parts, the sphere under the tabletop 26,8 and 34,1 cm. The `NW_CITY_CUPBOARD_POOR_01` — 16 parts cabinet. Deflection of the vertices at all three 0 cm. The barrel and the box are one shell in the class. `enable working-11` repeated: Mac working content matches set by byte.
- The wardrobe first rolled back on the shell. Shelves detector found at the grid Omni slot 6,4 cm niche 11 see where the sphere is 10 not even in the middle of the mess. This door is now considered closed ([physics](physics.md)).  30 originals and bytes of cache have not changed.
- `compose` carries `.convex-parts` and `.fracture` along with GLB. `enable` refuses if his desk or closet does not have fresh cache, and calls the team. Step inscribed in step 7 of the gate table.
-  `furniture-parts` booth with working content on Mac: items under the table and on the countertop, aisles, a bottle on the cabinet counter and performance pass.  `ragdoll` step is red: one part of the `NORMAL_01` table forms a wedge under the overhang on the end of the −x, and the body does not lie under the table top. Repairing a breakup is a separate debt.

**2026-11-02 —  `working-10` working content: the volume of the city roof.** The user accepted the dips and edge on all the roofs of the shingle in the game ("I accept") and, when asked about inclusion, replied: "Switch on". `working-10` = `working-9` (it was included in another session on the same day) without the `stairs-3` and `roofholes-2`,  `lightfix-2` carries `NEWWORLD/1_-1` and `0_-1`, plus `roofhole-materials-2` ( `OWN_ROOF_HOLE_DARK` material) and `cityroofs-1`: five pieces `0_-2`, `0_-1`, `0_0`, `1_-1`, `1_0`. Pieces of the city are built by the same edits on top of the base and carry the hut's dips B037, port staircase, edge M2 huts and stairs to the barracks (`harbour-stairs-kasern`accepted in play 2026-10-30). `building_set.py compose working-10 roofs-8 timber-7 barrel-wear-metal0 hut-10 market-15 quay-4 roofhole-materials-2 cityroofs-1 rigging-26 life-8 motion-5`. The only difference between the `working-9` set is the new material, two reassembled pieces and three new pieces;  Mac working content after `enable` matches set by byte.

**2026-10-30 —  `working-8` working content: roof failures.** User to the question about including the dips accepted in the game 2026-10-26: "Include". `working-8` = `working-7` + `roofholes-2` ( `NEWWORLD/0_-1` piece, materials `OWN_ROOF_HOLE_SHADE`, `OWN_ROOF_HOLE_WALL`).

**2026-10-25 —  `working-7` Work Content: The Port Ladder.** User about the steps of the port stairs: "It turned out as normal, we leave it". `building_set.py compose working-7 roofs-8 timber-7 barrel-wear-metal0 hut-10 market-15 quay-4 stairs-3`  `enable working-7`: `working-6` composition plus a piece of the `NEWWORLD/1_-1` world with steps. `compose`  `enable` now transfers edits to pieces of the world (`worlds/<МИР>/chunks/*.glb`): the piece belongs to one part, `enable` replaces `worlds/` working content. The registry received the form `worldchunk` (`registry.py`, `data/content/world-edits.jsonl`): script and editing commit, SHA-256 piece of base and result. Shooting on Mac with `quay-4`: the steps and the new texture of the stairs coincide in stripes, from the square and below you can see the steps.

**2026-10-24 — Texture Only waterfront.** User: "We’ll take what you said in our pipeline, try it in a new scheme on some new example", pilot – `harbour-quay` (his choice of the pilot). Seven Textures - Editing the Original, `quay-1`…`quay-3`. Reviewer R3 blindly, we have the best material in all verdicts; failures - twice in the original (symmetrical point of moss) and once in wavy strokes of editing on the `MAUER_01`. In passing found: the registry wrote the edits of the original "no original texture pixels"; now the input is taken from the source tool, the `market-13a`…`15` records are corrected. The second Qwen-Image-Edit-2511 (Q4_K_S on Ryzen via ComfyUI, script and weights removed) holds the layout but the fine detail does not add: on the wall 9,2 and 6,6 vs. 17,4 gpt-image and 8,2 in the stretched original. User: "We score on qwen, it does not suit us".  `MAUER_01` wall redesigned by new gpt-image: brief bans painted pattern (`quay-4`, P3 PASS / PASS). Users have included `quay-4` ("Yes:")Workable content on the Mac — `working-6` = `working-5` + `quay-4`.

**2026-10-22 — port-hut.** The walls, window-opening and gable hut (`HOLZWAND_01/02`, `GIEBEL_01`) and beam of `WOODBEAM_01` farms are built by the model in Blender in original size: [`hut_bake.py`](../scripts/content/hut_bake.py), `timber_bake.py beam01`.  `hut-4`…`hut-8` sets based on the original were filmed with `roofs-8` and `timber-7`. Reviewer R3 on `hut-8`long-side PASS in both orders, the pediment and the wall with the window are controversial ([report](../reports/content/remaster/harbour-hut/README.md)). User: "Yes, it was all good, it was great", included in the `working-3`.

**2026-10-22 — queue.** User’s decision: the queue must be visible what has been done to walk iteratively. The column Status was added to "the table"; `remaster.py queue` counts it from the gate of `asset.json`, `decide` prints a new phrase, the test compares the table. Next in turn — `harbour-hut`.

**2026-10-21 — pipeline.** The reasons: two misses of the concept of the port hut (the window is smaller and simpler than the original, the hut is smoother) and the processing that was previously carried out Codex. Done:
- this document, the list of rejected defaults, Skills `remaster`;
-  `remaster-reviewer` reviewer with calibration set;
- `remaster.py` and `building_set.py`.

Port hut transferred to pipeline by first asset.

**2026-10-21 — chorinis.** [`khorinis-art-bible.md`](khorinis-art-bible.md): neighborhoods with a place, residents, mood, materials and light; rules of quarters with scope by proportions of texture area (`texture_districts.py`); common materials and where they stand. Refurbishment of the lighthouse, gate and temple — `khorinis-bible.bench`. The design sheet takes the rules of the neighborhood from there by numbers. The user accepted the Bible and all the rules; common roof, beam and half-timbered remain the same for the port and the lower city.

**2026-10-21 — model.** The generator did not keep the shape of the `ROOF_04` shale: six rounds of concepts gave fish scales, the same tiles and a fictional shape. The code-drawn layout came out too new, clean, flat and flat. The slate is assembled by the model in Blender ([path](#material-from-the-model)). Heavy, manual split tiles: 12–22 mm, historical "heavy" slate - from 3/8 to 1 inch. The camera is tilted on 25° up the slope, moss and streams lie on masks, normal and roughness - from the model. User: It’s "super cool... we can make both models and textures at the same time". Done:
- `remaster.py import --map` keeps the model's cards next to the albedo;
- `building_set.py` takes them `"maps": "source"`;
- `capture-quality-pilot.sh` takes `QUALITY_PILOT_SCENARIO`: Same cameras in the evening, `city-roofs-evening.bench`.

Previous `slate_roof.py` removed. Next: Checking the A/B light in the game, then the `ROOF_01` shingle in this way and a shared library for materials from parts and atlases of objects.

**2026-10-22 — work-in `working-2`.** User: "Yes, let’s turn it on". `building_set.py compose working-2 roofs-8 timber-7 barrel-wear-metal0`,  `enable`: In the Mac working content, a new carved board is added `timber-7`. `scripts/ryzen-play.sh update` moved the set to `play-content` personal installation on Ryzen, the files matched Mac  SHA.

**2026-10-22 — first-time.** When asked if the roof, wood and barrel should be included, the user replied: "Yes, come on.".
- The `working-1` set consists of `roofs-8` roofs, `timber-6` wood and `barrel-wear-metal0` port barrel (model wear, non-metal hoops): 10 materials and barrel mesh.
- `building_set.py compose` now carries a mix of parts. Records of one part can share files: the barrel has wood and iron on the same satin.
- `building_set.py enable` copy-patter `~/.local/share/gothic-ai/content`,verifies SHA and replace only `materials/` and `meshes/`And the composition writes in `enabled.json`. The `enable` gate is recorded at `city-roofs` and `city-timber`.
- Checking for Mac. Main copy engine (`main` 817bd3e2), `JIVAT_CONTENT` not specified, barrel scenario in port with census. Game log: "materials: 10 entries", "meshes: 1 entries"from the working directory. Census: all ten textures and `NW_HARBOUR_BARREL_01` mesh replaced, their originals not opened.
-  Ryzen set not included. The default directory is read by benches, e2e and shooting the original of other sessions, so the personal installation needs its own folder, which is transmitted by the launcher.
- The carved board is remade separately. After its PR, the working set is reassembled with a new tree.

**2026-10-22 — original in native size and appearance ×4.** The user accepted the roofing and wood in the game: "Yes, cool... Let's all pour in.". Remark: There "are eights in the style of the infinity sign, and you made two circles. Well, it's basically a little thing". And the suggestion: "Before you redesign the texture, you can first upscale it, so you're more comfortable looking at the details".
- Reason for the sin: the measurement was carried out on the preview, cut down to 256 px on the long side. The `WOOD_ORNAMENT_01` carved board in the 128 × 512, frame bar 256 × 512 - twice as many previews, floor boards `WOOD_01` 1024 × 256 - four times. Already in its native size, it is visible that the tape is one: it crosses at the waist of eight, each loop has a dark crevice. View x4 from Real-ESRGAN on dev-ubuntu makes the lines even clearer, but finishes the tree around them.
- Done: [`original_view.py`](../scripts/content/original_view.py) takes top texture level from game archives, with `--upscale` adding a view ×4. Both types are Claude eye only, outside the repository; generator and cards are not ([boundary](own-content.md)). Form read by ×4, color and contrast measured by native. The snag is recorded by 5c in [default-list](remaster-defaults.md); carved board is remade by a separate task.
- Gate B3 both of them are recorded (`decide --gate ingame`), the source is copied on dev-ubuntu, SHA converged. Do `--stage done` lack of R reviewers1-R3 s PASS or DISPUTED.

**2026-10-22 — eight-board.**  `WOOD_ORNAMENT_01` thread rebuilt in the original size and on the form ×4 (user's comment about the eights, [default 5c](remaster-defaults.md)). Before the model, the course of each line is described in words:
- Eight is one tape with no beginning and no end. From the waist, she goes hollow to the right-up, bypasses the upper counterclockwise loop and returns to the waist from the top left. There, she crosses the first strand and also bypasses the lower loop. The strands touch both hinges and cross at the waist under ≈30° to the horizontal. On top lies a strand to the right side of the external loop.
- Loops are round. The loop at the square is longer: 16,1 cm from waist to edge against 14,7 cm at the outside.
- Inside the loop is a notch, on its left edge is a dark sickle. Outside right is a narrow black sickle.
- Square - recessed rectangle 6,6 × 11,8 cm (was 6 × 8 cm) in a standing frame with a width of 2,5 cm. The top and bottom of the frame merge with the tapes of the loops, on the right along the frame there is a black slot.
- Lily is not one lens, but three parts:
  - across the board of the 17 × 7,8 cm; it touches the outer loop, the inside on top of it is a dark sickle;
  - from the neck lens to the bud along the board, 5,5 × 10 cm, point from eights;
  - from the base of the bud, two sheets are bent there, the right one is longer.
- The original sickles are painted with light on the left. In the model, they are deep undercuts, so they darken from slit shading in any sun, like cracks. Nothing is added to the color over the shape.

The shape was compared by the imposition of the contour of the model on the appearance ×4. First, the loops were made with drops converging to the waist (spline on the reference points). The overlay showed that the original loops are round, and the strands touch them, as in the first building on the circles. Eight narrowed to measurement: 0,9 width.

The color of the merians in the areas of the original in the native size, the mask is the geometry of the model.  sRGB medians: tape in 1,8 times lighter boards and gray-brown, notch - 0,77 boards and warmer, sickles almost black. The former tape was solid cream color, now it is a fiber board, and the grooves outside are shallow and do not give a black contour.  `timber-7` Albedo Reduced to the Size of Original:

| | original | `timber-7` |
|---|---|---|
| quantile 10/30/50/70/90 | 11/33/56/84/125 | 12/35/57/84/115 |
| pixelation | 43,8 | 38,9 |
| median: tape/recession/board | 87 / 37 / 48 | 94 / 36 / 54 |

-  `timber-7` set: new carved board, the other four textures - as in the `timber-6`. `test_timber_bake.py` checks the measured places, one ribbon with a crosshair in the waist, sickles on its sides and a square in the frame.
- The previous `ornament-close` camera looked from below at the overhang in the shadow, the threads on it are almost invisible. New cameras are mounted on the corner pillars of the stables in the triangles of the world (`content-textures.sh --triangles`):
  - `ornament-post` — front pole in whole, with 3 m;
  - `ornament-eight` — its top eight, with 1,4 m;
  - `ornament-back` — post-post.
- In the game at noon, the drawing coincides with the original: eights are read with one ribbon with a crosshair, sickles are dark. The tape is clearer and a little warmer, the original it is grayer and blurred. Set is shown to the user; not included in the working content.

**2026-10-22 — model-wood.** User: "Let’s move in order" – after the barrel, redo `city-timber` in the same way as the roofs. Texture review R2 rejected `image_gen`: cracks of the frame beam are three times smaller and lighter than the original and go in straight parallel lines, the bar is read by a shield from boards. The frame timber is started `WOODBEAM_02`:
- Model — `timber_bake.py`. The face of the bar is a grid of heights 1 × 1 mm:
  - scallops, fibre, weathered pockets along the fiber, erased ribs;
  - cracks of the original in measured places: the main one is the whole length through the seam, with a step at the bottom, up to 3,6 cm wide and 5,5 cm deep; second-half; two-short;
  - the forged strip on the v 0,22–0,27 lies on the high edge, two nail-domes on the u 0,16 and 0,81.
- The bar is shown to the user.
- Surface - `image_gen` of old hewn oak (`city-timber-oak`), only fiber.
- Wear on masks: fiber muffled and translated into olive-brown tone of the original, light - in gray-olive. Still wet spots and weathered spots with sharp edges, the top above the strip is darker, the cracks are damp, from the strip down rusty columns, cracks inside are black in short AO.
- Reconciliation with the original preview after the median:

  | | original | ours |
  |---|---|---|
  | quantile 10/30/50/70/90 | 16/27/34/43/56 | 17/27/34/43/56 |
  | pixelation | 15,4 | 15,6 |
  | blockage 16 px | 9,6 | 10,2 |
  | near-black (cracks) | 7% | 5,9% |

  There's no green like the original.
-  `timber-2…4` sets are only the frame bar, the remaining four wood textures are original. Shooting in-game, three laps:
  - `timber-2`: light spots after bringing to the color of the original turned blue (correction adds blue to the whole albedo) and on the pier pole were read with smoke;
  - `timber-3`: the spots are warmer and remain olive; the sky is a stained gray tree the (sky is a stain 0,74);
  - `timber-4`:  0,80 raw tree, no glare. The median pier 0,0166 against 0,0183 the original has the same shade (G/R 0,87 against 0,86). Cracks deeper and blacker, the stripe is read with iron. The Fakhwerk is not distinguishable from the original.
- The other four are by the same builder, the bars are shown to the user. Reconciliation with the originals preview (10/50/90 brightness quantiles and pixel spread):

  | texture | original | ours | measure |
  |---|---|---|---|
  | ship-bar `WOODBEAM_03` | 38/56/79, 15,9 | 40/56/76, 14,0 | the v 0,72–0,76 strip, the nails on the u 0,31 and 0,66; three short cracks, no long ones (R2 slandered the past for making up) |
  | plainboard `WOOD_ORNAMENT_02` | 40/58/82, 16,2 | 40/58/80, 16,2 | dark line along the entire length on u 0,55, the knot on the bottom left, the whitewashed stripe on the left |
  | plank `WOOD_ORNAMENT_01` | 16/57/118, 39,7 | 18/57/115, 35,4 | from the top: lily, two rings in 0,42 width, square, two rings, lily, center u 0,44; rings and lines - light stripes between narrow grooves, the middle of the rings are cut out |
  | board `WOOD_01` | 20/50/78, 21,9 | 28/50/78, 21,9 | three boards with joints on v 0,32 and 0,67, 1,6 cm slits, three knots; moss 36% pixel-versus-pixel 37% (R2The moss was gone from the past) |

-  `timber-5` (all five) and `timber-6` (msketch boards by proportion of the original). In the game, the tree is not distinguished from the original. The mast was the same brightness (0,0097 vs. 0,0098), but its bright side is grayer: the sky is reflected in the materials with maps, like boxes. The floor of the torch boards is less green (G/R 0,92 vs 1,0).
- Two errors along the way: the bright spots came out in blue - the channel relations were set in sRGB, and the score is in linear;  `IRON` overlaid the surface number `IRON` - the same error as `GAP` in the shingle, now the colors are called `*_COLOUR`.

**2026-10-22 — model-hunt.** User: "Yes, let's take turns" - shingle, inside, then shared library. Done:
- The total part of the materials from the parts: `piece_bake.py`, `piece_scene.py`. The scene takes on a non-square period, the lower and upper plane of the part and the members of the face shape.
- Gonz `ROOF_01` built by model (`shingle_bake.py`):
  - 10 rows on the lines of the original rows, 14 puncture spruce gontins;
  - end 2,2–3,2 cm, each row lies on the bottom;
  - five failures in the original locations; reiki through a row, so in each failure one rake is visible, and in the large one - a cross with a rafter, like the original one;
  - windboard.
- Concept - a dummy, shown to the user.
- The surface of the tree is two `image_gen` (`city-roofs-shingle`) images, seamless along the fiber. Each gontina lies in the picture without a seam across the fiber.
- Wear on the model masks:
  - under each end is a dark damp strip with streams, the longest - under the joints of the row above, where water drains out;
  - green-moss ends and spots;
  - dirt cracks.
- Reconciliation to the original:
  -  p10/50/90 — 17/61/114 vs. brightness 17/58/116;
  - green moss on the light part of 17% vs 23%.
- At first, wet spots with a roughness of 0,55 gave in the counterlight white puddles of the sky. The wet tree is no longer ironed 0,72.
- `build.json` got `size`; horn squat 2048.
- Shooting in-game, three laps:
  - first: near our lighter and cleaner, median brightness 61 vs. 51, big dip like a window;
  - second, we added dark spots through the gontins, the rot in the dips and the tone curve, the median became 54;
  - third: in a great failure lies a long horn with a broken sharp end, like the original.
- The inside of `ROOF_INSIDE_01` is also a model (`inside_bake.py`):
  - the measurement showed a rare crate: narrow short boards 12–17 cm on 32 cm step with wide dark slits, as it is placed under a wooden shingle so that it dries up; slits reveal the inside of the gontine;
  - hewn rafters 42 cm in increments 4,8 m, strapping on the upper and lower edges;
  - soot thicker to the skate and at the rafters, dust on the parts of the boards, water spots on the places of dark spots of the original.
-  `roofs-7` set – all three roofs from models. The ceiling inside the game is the same brightness as the original: 12/13/16.
- Slate moved to the common stage, his former scene `slate_roof.py` removed. Albedo and normal accepted slate reproduced beatically.
- Atlases of objects (`bake_atlas.py`) got wear on the model, it is turned on by the setting keys: `crevice` (mud in the joints), `streaks` (rusty and dirty streams), `wet_roughness`. The streams look for a beam from each texel up along the surface. A straight beam up on a convex barrel found almost no hoop. The rust on the barrel went under the hoops. No object has been switched yet: everyone is checked in the game. The exception is the port barrel: with non-metallic hoops it is in working content with the 2026-10-22.
- When checking, there was an error in the map of shale roughness (attempt 6). Lanzosh after reducing gave values slightly above 1, when written in byte they were overflowing into the 0–11. As a result, 16 903, the moss points in the seams were mirrored and should be completely matte. The total recording of cards is trimmed to 0.1. Slate with corrected map - 7 attempt, set `roofs-8`.