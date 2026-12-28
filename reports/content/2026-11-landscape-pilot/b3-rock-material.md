# V3rock-stuff

Note on taking step B3 [landscape-plan](../../../docs/landscape-plan.md). The user chose it as the first step of the 2026-11-13 type ("Yes, material first") by frames and clip [layering](layers-probe.md).

**State (2026-11-13):**  1 (world projection) task accepted by the HR leader 2026-11-13 ([came out](#1-task-what-happened)); user acceptance - by the clip of the whole step.  2 (grass on the edge): the layer is molded, [came out](#2-task-what-happened); his material has gone through three depth circles, [came out](#grass-layer-material-with-depth): it's grass with a ripped edge, matte leaves, color and scatter in the fences on both types; [what else is wrong](#what-else-is-wrong) — light leaves near yellower and brighter than the original strokes, shadow darker at 9–16 %, repetition of 4 m weakened, but visible. Acceptance – for the host and user. [Bundles on the edge](#bundles-on-the-edge) (2 step, test without engine edits) passed two circles of 2026-11-14: hang from the end of the band in heaps and read wild grass over the stone; open shade in the sun - bundles are greener than the yellowed layer. Scans for 4 task selected and downloaded;  3 ahead.

## Goal

The cliffs of the island read like a stone from any distance, the place remains itself: grass and moss on the edges, a warm gray-brown tone. The test showed that it gives the material, not the form. The step turns the trial set into a real one: without seams and stretching the scan of the original, without readable repetition, with grass on the edges, at a price that the frame holds.

Earth - second half B3 It goes after the rocks and with the grass (step B5): flat scan of the earth without grass from afar loses to the original ([scanner](../remaster/megascans-pilot/README.md)).

## Standard and numbers

| What | Value | Wherefore |
|---|---|---|
| Camera density | 500–1000 pixels per metre; Current 43–58 | layering |
| Rock of the island | 1,68 km², 35 texture; five-plate 95 %: `NW_NATURE_STEIN_07` 58 %, `_03` 27 %, `_02` 5 %, `_06` 3 %, `_01` 1,5 % | piece-counting `NEWWORLD` |
| `STEIN_07` | 977 thousand m² on 11,9 thousands of triangles: distant mountains, near almost no | there |
| Cool | 55–81 % squares of each five steeper 50° | there |
| Grass stripes | `STEIN_02`, `STEIN_04`: v from 0 to 1 in height grass in v = 0 (in `_04` and y v = 1) | layering |
| Colour | equal average textures give the wall in the sun 1,4–1,5 times brighter than the original; staffing amendment 0,78 / 0,72 / 0,56 | layering |
| Breed | squirt `marble_cliff_03`; there is no separate confirmation of the breed standard from the user, the direction is taken from the frames with this scan | layering |

## How Others Decide and Traps

Source: [note-book](../../engine/2026-11-12-world-detail/research/terrain_materials.md) Study.

- **Cool - projection across the world.** Three-plane projection costs 3 sample per map, two-plane (Quilez) — 2: take the two main axes of normal. Derivatives count themselves, otherwise on the change of plane mipa jump. Normals (±1, ±1, ±1) have a double-plane defect.
- **Normal on projection** they turn each side of the plane and fold it; the general tangential base is wrong for them.
- **Repeats** hide with a large hue map, the same texture on a large scale at a distance and random shift of cells. The latter in the layered rock cuts the layers (sample: stacking `offset`).
- **Grass and moss on top, stone on the side** — the rule of tilt and height common to Witcher 3, Call of Duty, UE.
- **Mixing by height** it gives a ragged, not a blurred, boundary of layers.

## Engine capabilities

- Material by name of textures: `materials/materials.json` - color maps, normal and ORM, `scale`, `antitile`. The data of the material in the shader - `Bucket` (`Jivat/shader/scene.glsl`), fills in `drawbuckets.cpp`.
- Shader `Jivat/shader/materials/main.frag` writes G buffer; normal from the card is built on the screen derivatives of the position and UV (`mappedNormal`), there are no tangents in the top. The world position of the pixel in this passage is.
- What's not: projections across the world, second layer of material, major variation. The color of the top of the world mesh is free (not used in the frame), but the format of the pieces is now changing in step D3 No new data is added to the top with this step.
- Reflected light takes the color of the material by sweeping the mesh; how he's going to behave with projection, figure out the problem 1.

## Approach

Three Engine Tasks and One Content. Render code writes and receives Claude.

1. **Projection in the world.** Field of recording material, for example `"projection": {"tile_m": 5.75}`: maps are taken on the world position in the two main planes of normality. In the lateral planes, V is the height of the world, so the layers are horizontal on any edge; top-plane XZ. Normals are rotated in planes, derivatives are clearly specified. It works on the world's smack and on static smacks with the same material. Remove seams and stretching of the original and layout strip.
2. **Grass on the edge.**  `"fringe"` field: second set of cards (grass, moss) over the stone. Where to be, says the original: the `STEIN_02/04` band coordinate v is the height above the edge, the artist of the original has already marked her grass. Weight - v strip with a ragged edge on a mask; the layer is taken by projection across the world. No new data in the mix is needed. Real hanging bundles will add vegetation (B5).
3. **Variation without rupture.** Large hue noise around the world (several percent brightness, tens of meters) and mixing the same maps at ×4 scale with distance. No cell shifts.
4. **Scan set.** Materials for five textures and their relatives (`STEIN_01…08`, `DARKWOOD_FELS`, `CAVEWALL`): 2–3 scanned CC0 of the same breed so that the adjacent walls are not the same;  `STEIN_07` is the same stone on a large scale. The color of each is calibrated by game frames with a separate (script the "original/new ratio" on the same pixels). The grass edges - its material. Assembly is descendant [`landscape_probe.py`](../../../scripts/content/landscape_probe.py); new CC0 downloads with user permission.

Procedure: 1 → 2 → 3;  4 is next to each other, and its color is finally calibrated after the task 1.

###  4 task: selected scans

User allowed downloading 2026-11-13. All with Poly Haven, CC0, 4096 px, outside git in `~/.local/share/gothic-ai/content-sources/landscape-probe/` (818 MB together with the sample, list - `credits.json` in the same place). Preview selection, before game frames it's preliminary.

| Scan | Size | Where |
|---|---|---|
| `marble_cliff_03` | 5,75 m | near walls: `STEIN_03`, `_02`, `_04` (already in sample) |
| `marble_cliff_01` | 4,3 m | same rock with vertical blocks: second wall so that the neighbors are not the same (`STEIN_01`, `_06`, `_08`) |
| `marble_cliff_05` | 20 m |  `STEIN_07` Mountains: Large scale, no small blocks |
| `mossy_rock` | 3 m | stained stone: tops of ledges and damp places |
| `sparse_grass` | 2 m | edge-layer grass (task 2) |
| `grass_medium_01` (model) | — | bundles of grass with cards with a transparency map: the ripped edge of the edge now, the hanging bundles in B5 |

Spare from the sample: `rock_face_03` (stone without layers), a set of boulders `rock_moss_set_01`.

## Acceptance

- **Task 1:** frames of the sample layers in the same place: the layers are horizontal on each face, there is no dark rectangle on the boulder, there are no stretched faces; pair post-extension. The price of the frame in this place against the current set.
- **Task 2:** ledge from a distance ([sample-frame](shots/layers-ledge.jpg)) and a wall by the road: grass on the edges in place, the edge is torn, without the pixels of the original.
- **Task 3:** arch at the gangster camp with 30–60 m: repeat is not read.
- **Step whole:** user on the pilot's pass clip "now | material", day and evening, near walls and distant mountains; price `perf-content.sh`; Mac measured.

## What we don't know

- The price of a two-plane projection with three cards and a second layer in the frame on RTX 3080 and on the Mac.
- Will one family of scans be enough for the entire island or the dark forest and caves have their own breed.
- Memory: one 4096 — 44 MB of three cards.

##  1 task: What happened

2026-11-13.  `"projection": {"tile_m": 5.75}` recording field: record cards are taken by world position, `tile_m` meters of the world for repeat; `scale` fails. Code - [`material_projection.glsl`](../../../Jivat/shader/materials/material_projection.glsl), parsing and failure - `resources_textures.cpp`, `Material`, flag `BK_PROJECTION` in `drawbuckets.cpp`; how to do this: Projecting "the World" in [material](../../../docs/own-content-textures.md#maps-and-render).

**Approach.**
- Two planes (Quilez): the main and middle axis of normal, the proportion of `clamp((|n| − 0,577)/0,423)` squared; the share below 1/64 is zeroed, both shares are recalculated the same (on 45° - exactly 0,5 and 0,5), so the second plane is selected only on the faces of 37–53° from the axis, otherwise one sample per card.
- The planes and their shares are selected according to the normal vertex kept within 20° from the normal of the vertex itself (`cross(dFdx(pos), dFdy(pos))`; constant `ProjectionLimit*`). The solution of the leader after two samples ([sheet](shots/projection-plane-choice.jpg)): one normal face of the share is constant on the triangle and jump on its edges - flaps on the faces of almost one slope; at one normal the vertices of the lobes are continuous, but at the cliffs Gothic it moves on sharp edges from the boundary to 45°, the plane lies across the face and smears it. Within 20°, the normal vertex is taken: the fractions are continuous, the faces to 40° to each other continue the pattern without breaking; further - the normal edge, turned to it on 20°: the plane is not further than 20° from the edge, the stretch is limited, the cliff remains only on the sharp edge. Bases of normal are still on the normal shading.
- In the side planes v = is the height of the world (down, like the v engine) u – along the edge, so that cross(u, v) looks outward and the pattern does not mirror; top and bottom, flat XZ.
- Sample gradients – `dot(dFdx(pos), ось)·k·mipGradScale`, common to both planes: no mipe jump on a plane change.
- Normal: in each plane, the basis of `mappedNormal` of this flat sweep is the surface gradients u and v, `ось − n(n·ось)`, with a screen detector sign and general normalization over a longer length; then the two normals mix. On the boundary along the axis, the basis coincides with the fact that `mappedNormal` builds on a UV mesh laid similarly.
- Ray Tracing: GI (`probe_trace.comp`) samples and track tracer take the `textureLod(..., uv меша, 0)` hit color - by scanning the original, without the original `scale`. For projection, it is left: the same texture in other coordinates is a believable color of the rebound.

**Footage**, Ryzen, 2560×1440, screenless, one binary; left - a sample set as is (original sweep, `scale` 2/2/1), right - a copy with a projection on three records `NW_NATURE_STEIN_02/03/04`, `tile_m` 5,75.

![road-2](shots/projection-road-2.jpg)
![road-3](shots/projection-road-3.jpg)
![road-4](shots/projection-road-4.jpg)
![ledge](shots/projection-ledge.jpg)
![arch](shots/projection-arch.jpg)
![eve-3](shots/projection-eve-3.jpg)

- **`road-2`, `road-3`, `eve-3` — roadside.** The plates are horizontal throughout the wall, there are no seams of sweep. The sloping stripes of the original are gone. Near boulder on the left on `road-3` and `eve-3`: the large facet goes through its triangles in one pattern; the face on the right is visible almost from the edge, the picture is compressed from the angle. The pattern changes on the sharp ridge between them.
- **`road-4` — boulder** ([three ways](shots/projection-plane-choice.jpg)). There is no strip on the left (side there were normal peaks). There are no triangular patches in the middle of the boulder (there were normal faces): the frame differs from the normal face run only on five faces, each changes completely, in part of the face nothing has changed. Where the pattern still changes: a long rib between the inclined top and the sheer side, the ribs of the left inclined face and the ridge above it - the ribs on which the light changes, that is, the faces diverge much more 40°. Inside one face of the line of change of shares is not visible on any frame.
- **`ledge` — ledge.** The plates are horizontal on both sides, the angle joins. Reading a repetition of the picture with a step 5,75 m across the width of the wall – this is a task 3.
- **`arch` — arch.** A single layered stone instead of flaps of different density; same repetition of large blocks on a large wall.
- **Wall and Arch against the Past Leafs.** On `road-2`, `road-3`, `eve-3`, `ledge`, the frame from the run on the normal face is different  0,3–2 % pixels (24 threshold from 255) – individual faces; seemingly unchanged. `arch` differs by 21 %, but the ground and grass are also different: the angle of `arch` shifts from run to run between the (two previous runs - the same ones are the same 21 %).
- **Brightness.** Average brightness of the rock on the frame against the scan of the original: `road-2` 1,00, `road-3` 0,99, `ledge` 0,99, `road-4` 1,02, `arch` 1,00.

**What's wrong.** On the boulder, the pattern changes along the sharp ribs (more 40° between the faces); their rounding under the new material is a matter of geometry (B2 as a secondary step,)not to this end. Repeating 5,75 m on large walls is a challenge 3. Task accepted by the personnel leader 2026-11-13; user takes a full step on the video.

**Cost.** Sample per pixel: UV mesh - 3 (color, normal, ORM), with projection - 3, on the faces of 37–53° from the axis — 6. The time of the `road-3` graphics card is the `rock` seat of the `scripts/perf.sh` ([`perf-rock.bench`](../../../scripts/bench/perf-rock.bench)): RTX 3080, 1920×1080, full resolution, VSM, `gq quiet`, 8 s `perf sample` (970–1048 frames), median `gpu_ns`. The rock - about half the frame.

| Run |  UV messes | projection |
|---|---|---|
| Scene, 1 I pair | 2,45 (two-level shots, p95 3,23 – warming up) | 2,79 |
| Scene, 2 I pair | 2,78 | 2,83 |
| Scene, couple with `JIVAT_GPU_PASSES=1` | 2,75 | 2,98 |
|  `GBuffer` pass in the same pair | 0,358 | 0,418 |

Projection adds G buffer pass 0,06 ms (+16 %); the remaining passes in this pair diverge by the amount of noise (−0,13…+0,03 ms). By frame, the entire difference in 0,01–0,05 ms in the second pair, in pairs broken down - 0,23 ms, of which 0,06 — G buffer; repeats one by one, the spread between launches of the same set - up to 0,3 ms.  1920×1080 resolution, not 2560×1440 frames: screen Ryzen 1920×1080.

How measured: the test environment window on the Ryzen desktop was frame per second (the world behind 300 did not boot), so `PERF_ENV` carried a frame per second `TEMPEST_OFFSCREEN=1`. Without the screen, the test bench rejected the run by `appcadence` (the frequency of the display without a screen makes no sense), but the `gpu_ns` command buffers do not depend on the display, the number above is from the `frameprofile.csv`. The assembly of the test bench with a profiler did not link `content-convert` (Tempest with frame counters, and `frameprofile.cpp` in the converter is not) - on runs the test bench was going with the same editing that `main` received in parallel (`883ae3226`).

##  2 task: What happened

2026-11-13. The recording field next to `projection`:

```json
"fringe": {"albedo": "landscape_fringe/albedo.dds", "normal": "landscape_fringe/normal.dds",
           "orm": "landscape_fringe/orm.dds", "tile_m": 2, "top": [0.20, 0.40], "bottom": [0.14, 0.26]}
```

`top`  `bottom` is the proportion of v from the top edge (v = 0) and from the foot (v = 1): all the way to the first, bundles to the second; one-off.  `STRIPS` tests: `STEIN_02` has only `top` 0,20/0,40,  `STEIN_04` `top` 0,17/0,33 and `bottom` 0,14/0,26. Code - [`material_projection.glsl`](../../../Jivat/shader/materials/material_projection.glsl), parsing - `resources_textures.cpp`, `Material::Fringe`, flag `BK_FRINGE` in `drawbuckets.cpp`; how to do it – the "grass on the edge" item in [material](../../../docs/own-content-textures.md#maps-and-render).

**Weight.**
- Where: d – the proportion of v from the edge. `t = (d − сплошь)/(конец − сплошь)`: less 0 is grass, from 0 to 1 is the zone of beams, then stone.
- Flight v. At the top of the island's stripes, v goes beyond 0.1: at the edge to −0,1, at the foot to 1,39 (37,9 thousand vertices `STEIN_02/04` in pieces `NEWWORLD`). On `fract` flight at the edge gave a strip of bare stone over the grass, at the foot - grass at the wall without a lower stripe. Therefore, v from −0,05 to 1,5 is considered the same band and pressed against 0.1, then repeating as in the texture.
  - At the foot tolerance is wide: not a single triangle lies entirely above 1, so any v > 1 is a flight.
  - The edge tolerance is narrow: the bands repeated in −1.0 approach 0 at their foot (68 triangles within the range 0,1). The 0,05 tolerance covers the 341 of the 379 edge flights and touches the foot of the 24 of such triangles.
  - In the types of shooting, flights are tiny: in 40 m from `road-*` 25 triangles, at the foot to 1,022, at the edge to the edge of the sky −0,012. In the frames before and after editing, no more than 14 pixels of grass per view (0,00–0,14 % of the frame) change - the artifact was, but not visible, the sheets were not reshooted.
- In the zone of beams, a pixel is a grass where the layer height is greater `t`. **Height - Blue channel of the ORM layer** (there is no metal in the grass, shader writes metal 0). The assembly ranks it **on each mipe separately**, so the proportion of grass at the threshold of `t` — `1 − t` at any distance. Without this, the mips averaged the height to the middle, and issued the threshold cut a flat line on `t ≈ 0,5` (circle 1, `road-2`).
- Wandering: both shares are multiplied by `1 − 0,45·(0,5 + 0,5·n)`, n - smooth noise of the world XZ (9 m 2,25 m-weight 0,8 and 0,2). The band only narrows to a 0,55 record and never wider than the record.
- A pixel is a grass or a stone in its entirety: color, (normal the same planes and bases as a stone), ORM. No blur strip, edge smooths out TAA.
- Samples: stone - 3 (6 on the faces of 37–53°), as in the problem 1. A pixel of grass takes maps of grass instead of stone cards. In the zone of beams, the ORM layer is added (1–2 of the sample), it also goes to the G buffer if the pixel is a grass.

**How the cards reach the shader.**
- **Bindless** (Vulkan  Metal Tempest is one path of descriptor arrays:)three layer maps go to the same `textureMain`/`textureNormal`/`textureOrm` after buckets and animation frames, under one number in all three (`DrawBuckets::fringeMaps`, one entry per set of cards). Number - in `fringeTex` bucket. Normal and ORM arrays are achieved with empty slots before this number.
- **Slots** (without bindless or frame animation)material: three new 23–25 bindings in G card material buffer; layerless, there's a backup texture.
- Bucket grew from 96 to 128 bytes: number, repeat ratio, four shares and alignment.
- Streaming asks for layer maps by rock density (`implTextureDemand`): at 2 m vs 5,75 m, it is smaller than the layer is needed, but not coarser.

**Where does he work.**
- Vulkan, bindless — scoring.
- Vulkan, slots (`-bl 0`): frame `road-3` test bench with grass in place, from bindless differs by 1,4 % of pixels (the tree rocks).
- **Metal Tempest (tested 2026-11-30, #1317 closed):** Mac M1 Pro, build `main` (`550d6d4cd`), 1600×900, `rock-grass-tufts-3` set, `road-3` types and `ledge`. Both paths are completed – bindless (`hits=140 misses=0 failures=0`) and `-bl 0` slots (23–25:  33 slot MSL shader and 16 pipeline, `failures=0`). The grass on the edge of the `NW_NATURE_STEIN_02/04` stripes is in the same places as in the Vulkan;  bindless and `-bl 0` — 0,77 from 255  `road-3` and 0,59 on `ledge` (spruce and beams swing).

![Mac Metal bindless and -bl 0 on road-3](shots/fringe-mac-road-3.jpg)
![Mac Metal bindless and -bl 0 on ledge](shots/fringe-mac-ledge.jpg)

**layer** — `sparse_grass` (Poly Haven, CC0), 2048 px, 2 m: [`landscape_fringe.py`](../../../scripts/content/landscape_fringe.py) copies the 1 task projection set and adds a field to two bands. There are no pixels of the original in the cards: only the average color of his painted grass is taken from the original (pixels of the mask sample).
- Color = scan × (medium grass of the original / medium scan) × screen correction.
- Circle 1, stone correction 0,78 / 0,72 / 0,56. On the same pixels of grass (`ledge` and `road-3`,  RGB) linear original/new = 1,246 / 1,328 / 1,422: new darker and yellower.
- Circle 2,  0,97 / 0,96 / 0,80 (total amendment  0,913 / 1,54 / 0,935): 1,06 / 1,08 / 1,27 – by R and G discrepancy 6–8 %, the original is blue by 27 % higher (its grass is greyer). The third circle of color was not.

**Footage**, Ryzen, 2560×1440, binary; "now" - without its content, "projection" - set of 1 problem, "projection and edge" - `rock-fringe-2` (2 circle correction) on the final shader.

![ledge](shots/fringe-ledge.jpg)
![road-2](shots/fringe-road-2.jpg)
![road-3](shots/fringe-road-3.jpg)
![eve-3](shots/fringe-eve-3.jpg)
![arch](shots/fringe-arch.jpg)

The place of grass is checked with the sample layout (pixels of the original on the same lines v, except for frames do not go) and three circles per sample `road-3`:

![place road-3](shots/fringe-placement-road-3.jpg)
![circle road-3](shots/fringe-rounds-road-3.jpg)

**My analysis, by species.**
- **`ledge`.** The grass on the top of the lower ledge and a narrow strip along the edge of the upper one - in the same place where the original. **What's wrong:** the slope is read with a flat olive carpet, lighter and square of painted grass with its bright stems and dark lumens. The lower edge goes along the rib between the ramp and the wall and issued almost straight from a distance: small torn shreds, no tufts hanging through the edge (this is B5).
- **`road-2`.** Grass at the edge of the wall - tattered scum on the stone, like a thin strip of layout; tree-shaded.
- **`road-3`.** On the left, the edge of the grass, like the original; right-hand side of the stingray - stone with scraps of grass. The edge is ripped and wandering. There are no stretched beams, no seam on the plane change. **What's wrong:** islands of grass on a plumb nearby are read more by moss spots than by grass: the scan is taken from above and on the wall remains a view from above. The illuminated top of the wall near the house is slightly lighter and yellower than the grass of the earth next to it.
- **`eve-3`** (17:30). The stingray is dark olive, near the ground does not glow or blacken.
- **`arch`.** No grass: the arch does not have `STEIN_02/04` strips - it should be.
- **Circles of seats.**
  - Circle 1: the view is lighter and yellower, issued a flat line.
  - Circle 2: color and height in mipam.
  -  3 Circle, after analyzing the cause, not selection. Wandering widened the band to 1,55 share of the record, and the grass lay below the end of the painted grass: on the `road-3` right, the layout and the original show the stone, and it was completely green. The scanner checked on chunks of `3_-2…6_1`: v bands almost everywhere in 0.1 (from −0,03 to 1,12), so the v space is the same as the original texture. The reason is a multiplier greater than 1, it was removed: the band only narrows.

**Cost.** Place `rock` test bench (`road-3`): RTX 3080, 1920×1080, without screen (`TEMPEST_OFFSCREEN=1`, the test bench rejects the run on `appcadence`, the numbers - from `frameprofile.csv`), `gq quiet`,  `gpu_ns` median per 8 s (1001–1042 frame) "Projection" - with limited 1 problem selection rate, the price here is taken for the first time.

| Run |  UV messes | projection | Projection and edge |
|---|---|---|---|
| Frame, `JIVAT_GPU_PASSES=1` | 2,52 | 2,65; 2,54 | 2,57; 2,53 |
|  `GBuffer` pass is also there | 0,315 | 0,380; 0,364 | 0,379; 0,375 |
| Undistributed footage | 2,54 | 2,58 | 2,44 |
| Slots (`-bl 0`): frame / `GBuffer` | — | 4,03 / 1,020 | 4,14 / 0,942 |

- The limited-selection projection adds G buffer pass 0,05–0,065 ms (+16–21 %), as does the 1 run over the normal edge edge (+0,06).
- Cromka - another 0,00–0,01 ms: pixels of grass take maps of grass instead of stone maps, extra samples - only in the zone of bundles.
- The whole frame of three sets within the noise of repeats (2,44–2,65 ms).
- The path with slots is twice as slow by itself (340 frames per 8 s a single frame); the edge is not visible in the background of noise.

## Grass layer: material with depth

2026-11-13, step 1 [grass-studies](../../engine/2026-11-13-grass/README.md#6-a-way-for-us). The engine and shader are intact, the position of the layer (`top`, `bottom`) is the same: only three layer maps change and its repetition is repeated.

**Outcome.** Three laps made. The layer is read by grass with a volume: leaves, buds, dark lumens, the edge is torn with tongues on 0,3–0,8 m. In 3 circle, the leaves are matte: the paleness in the sun and the glow in 17:30 are gone, the grass is green. Average color and range on `ledge` and `road-3` - in the fences: brightness original / layer of 0,94 and 1,07, spread 0,90 and 1,14. [What else is wrong](#what-else-is-wrong): near the light leaves are yellower and a fifth brighter than the original strokes, in the shade the layer is darker by 9–16 %, the `road-2` stingray is darker by 20 %, the repetition of 4 m on the long edge is weakened, but not removed.

**How it's assembled.**
- **Burning** — [`grass_patch.py`](../../../scripts/content/mesh3d/blender/grass_patch.py), Blender 5.2 windowless, Cycles on GPU Mac.  4 × 4 m patch, torus: beam at the border repeated on the other side. The camera is orthogonal, looking down exactly one repeat.
  -  17 beams of `grass_medium_01` (Poly Haven, CC0), the earth beneath them — `sparse_grass`. Leave cutout is a separate `…_alpha_4k.png` card: in glTF it is not, without it, spikelet cards are baked with black spots.
  - The arrangement is led by four fields, repeated with a patch: strength (high heaps against short sod), dryness, baldness, tone of the bundle. Bundles are 1,5–2,3 -fold larger with leaves stretched 1,3–2 times and tilted to 15–45°, the fifth part lies on the 45–68°. The slope is more often directed to the bottom of the picture: on the wall the layer lies lines down, there the leaves hang down.
  - Total 2716 beams (4481 object with repeats at borders), of which 53 spikelet and 1466 single leaves. Dry blade of grass - every fourteenth, in a dry spot - up to a third.
  - Five passes, each in a separate render: color, height, normal, scan roughness and the fraction of white sky that a blade of grass receives (with re-reflection and leaf lumen 0,2).
  - 4096 px,  4 samples for color, height, normal and roughness (7–10 with each), 16 to light (285 s). Total 5,3 min.
- **Build** — [`landscape_grass_layer.py`](../../../scripts/content/landscape_grass_layer.py): copy `rock-projection-world` and add the `fringe` field to two bands.
  - **Darkening in color.** Color = albedo × fraction of sky × (0,22 + 0,78 × fraction of height^1,5). Share of height - the height of the blade of grass against the top of the grass in 12 cm around. AO the engine extinguishes only scattered light, so the shadow between the blades of grass in the sun is visible only if it is in color.
  - **Spots** baked, not counted by shader: buds and sod, lash to the ground, tone of 0,62–1,12 bundle, dry grass. The relapse grew from 2 to 4 m to fit the spots into it.
  - **Color meterings are averaged in linear light.** General Writer DDS Averages Coded Values. In grass with light tips over dark lumens, this darkens the mipas: 0,88 on the second, 0,79 on the fourth, 0,75 on the last. With my writer, 0,99–1,00 is all about.
  - **Range height** (blue ORM) – height of grass blades plus 0,6 from the top of the grass with a plume down the picture fading in e times in 0,5 m. Under the keel, the shader threshold leaves the tongue of the grass, and not a fringe of individual grasses. Ranked on each meep, like the previous layer.
  - **AO** — the proportion of the sky in the degree of 0,3 (average weight of 0,88 instead of 0,67): the shadow is already in color, and in the shadow the engine would overlaid it a second time.
  - **The stains that are left out of the replay are muted** (circle 3). Brightness blurred at 0,15 m is limited by 1,45 average repetition. The two lightest baking buds were 1,97 and 1,78 medium, became 1,64 and 1,62: limited blur, the middle of the bud remains bright. Third — 1,53. The baking hasn't changed.
  - **Scattering** —  1,17 above the brightness around its average. With it, the repeat scatter when the original texel (1 cm) is 0,80 average, like the original painted grass: 0,803 on the 144 417 pixels of her mask in both stripes (the same pixels from which its average color is taken).
  - **Normal** — baked, on 0,35, turned to the plane.
  - **Roughness** —  0,85 floor plus 0,15 from scan, average 0,96 (circle 3). The scan as is - 0,70, grass from 0,44: in our render, such leaves give white glare, this is [pallor](#1-and-2-circles-cause-of-pallor-and-trial) circles 1 and 2.
- **Measurement** — [`landscape_grass_measure.py`](../../../scripts/content/landscape_grass_measure.py). A mask kit (`--mask`) paints a solid strip of layer with purple; its pixels without fringe in 2 px and have common pixels of grass. According to them - the channel average and the brightness spread (standard deviation) in the linear RGB of the frame.
  - **In the 3 circle corrected strip selection.** In the shadows, the sky makes purple blue: red is about half blue. Previous check "red and blue differ less than twice" cut shadow pixels in the middle, and the measurement got their part, depending on the roughness of the mask. Now you take the whole strip 130 524 pixel on `ledge` instead of 122 061, 55 572 instead of `road-3`  40 973.
- There are no pixels of the original in the cards: only the average color of his painted grass is taken from the original.

![layer-and-edge](shots/grass-layer-tile.jpg)

On top is one repeat, 4 × 4 m. Below - a layout of the wall 8 m: a solid band 1 m and the zone of the 1,2 m.

**Sizes.** Repeat 4 m, 1024 px per meter, as in the previous layer. Color and ORM — DXT1 4096 px over 11,2 MB normal DXT5 4096 px, 22,4 MB.  `rock-grass-3` — 85 MiB: `rock-projection-world` 43 MiB and 43 MiB.  `rock-fringe-2` — 53 MiB.

### Colour calibration

Original `JIVAT_CONTENT=`, "now" — `rock-fringe-2`. Average R / G / B and brightness in linear RGB frame, ratios are original/layer. Fences: average brightness within 10 %, scattering — 25 %. Table shot in 3 circle on the entire band, all sets - again. The numbers of 1 and 2 circles are taken on a part of the band and lie [below](#1-and-2-circles-cause-of-pallor-and-trial) as history: they cannot be compared with this table.

| View, pixels | Set | Average R / G / B | Brightness | Scattering | Original/layer, R / G / B | Brightness | Scattering |
|---|---|---|---|---|---|---|---|
| `ledge`, 130 524 | original | 0,0504 / 0,0519 / 0,0131 | 0,0487 | 0,0411 | | | |
| | Current | 0,0465 / 0,0479 / 0,0108 | 0,0449 | 0,0244 | 1,083 / 1,083 / 1,214 | 1,085 | 1,682 |
| |  3 circle, first assembly | 0,0509 / 0,0523 / 0,0120 | 0,0491 | 0,0434 | 0,990 / 0,991 / 1,094 | 0,993 | 0,947 |
| | **circle 3** | 0,0541 / 0,0553 / 0,0132 | 0,0520 | 0,0460 | 0,931 / 0,937 / 0,997 | 0,937 | 0,895 |
| `road-3`, 55 572 | original | 0,0708 / 0,0685 / 0,0140 | 0,0650 | 0,0695 | | | |
| | Current | 0,0651 / 0,0647 / 0,0112 | 0,0609 | 0,0475 | 1,087 / 1,058 / 1,246 | 1,067 | 1,462 |
| |  3 circle, first assembly | 0,0623 / 0,0607 / 0,0114 | 0,0575 | 0,0579 | 1,136 / 1,128 / 1,232 | 1,131 | 1,201 |
| | **circle 3** | 0,0661 / 0,0642 / 0,0125 | 0,0609 | 0,0608 | 1,071 / 1,067 / 1,118 | 1,069 | 1,142 |
| two-sided, 186 096 | original | 0,0565 / 0,0568 / 0,0134 | 0,0536 | 0,0518 | | | |
| | Current | 0,0521 / 0,0529 / 0,0109 | 0,0497 | 0,0339 | 1,084 / 1,074 / 1,224 | 1,078 | 1,529 |
| |  3 circle, first assembly | 0,0543 / 0,0548 / 0,0118 | 0,0516 | 0,0483 | 1,040 / 1,036 / 1,134 | 1,039 | 1,072 |
| | **circle 3** | 0,0577 / 0,0580 / 0,0130 | 0,0547 | 0,0510 | 0,979 / 0,980 / 1,032 | 0,981 | 1,015 |

- **First round assembly 3.** The floor roughness of 0,85, the indicator of 1,17,  1,104 / 1,141 / 0,898 amendment: 2, multiplied by the ratio of matte sample, equally between species (mean geometric `ledge` and `road-3`).  `ledge` 0,99, `road-3` 1,13 - behind the fence on the 3 point. Relationship sample was filmed on a part of the strip, with half a shadow; species diverge in different ways throughout the strip.
- **Circle 3, summing up.** Same build with 1,183 / 1,218 / 1,070 correction: first multiplied by the geometric mean of two species (1,061 / 1,057 / 1,161) to the degree of 1 / 0,85 per tone curve. Baked-color multipliers 5,88 / 6,05 / 2,65. The frame responded to +7 % in color by increasing the brightness of the 6 %. This is the second build and the second shot of the new layer in a circle instead of one ordered: without it, `road-3` remained behind the fence.
- **The fences are in good condition** on every species and together. Brightness: on `ledge`, the layer is 6 % lighter than the original, on `road-3`, 7 % darker, together on 2 % lighter. Scatter: by `ledge` on 12 % higher than the original, by `road-3` on 12 % lower together 1,5 below.
- **One amendment does not reduce both types to the original.**  `ledge` and `road-3` remain 14 % (0,937 vs. 1,069), the difference is divided equally. The previous layer is not broken (1,085 and 1,067). I didn't measure the cause of the gap.
- **Blue**  1,00 on `ledge`, 1,12 on `road-3`, 1,03 together; formerly 1,21–1,25.
- **Scattering** the previous layer – 0,59–0,68 from the original, new — 0,88–1,12. Scatter within 16 px (Curtains without light and shadow): the former layer 0,39–0,49 from the original, from the new 0,81–1,13.

The same pixels divided into illuminated and shadow, brightness original / layer:

| View, pixels | Now: light/shadow | Circle 3: Light/shadow | Circle 3, the whole view |
|---|---|---|---|
| `ledge`, 130 524 | 1,08 / 1,14 | 0,93 / 1,10 | 0,94 |
| `ledge-near`, 341 993 | 1,08 / 1,20 | 0,93 / 1,16 | 0,94 |
| `road-3`, 55 572 | 1,06 / 1,13 | 1,06 / 1,16 | 1,07 |
| `road-2`, 39 162 | 1,19 / 1,05 | 1,20 / 1,09 | 1,19 |
| `eve-3`, 54 773 | 1,04 / 1,12 | 1,00 / 1,16 | 1,04 |

Brightness: A quarter of the lightest and a quarter of the darkest pixels of the band of each frame, red to green (R / G), original/circle 3:

| Type | Light quarter, R / G | Its brightness, layer to the original | Dark Quarter, R / G |
|---|---|---|---|
| `ledge` | 0,92 / 0,97 | +7 % | 0,84 / 0,78 |
| `ledge-near` | 0,92 / 0,97 | +21 % | 1,16 / 1,10 |
| `road-3` | 0,98 / 1,02 | −12 % | 0,84 / 0,79 |

### Footage

Ryzen, 2560×1440, binary. In each sheet, the whole shot is on top, the grass cutout is on the bottom: "the original | layer is now | new layer.". New layer - `rock-grass-3`, circle 3.  `ledge-near` view added to the script: camera in 5 m from a strip of grass at the top of the bottom wall of the ledge.

![ledge](shots/grass-layer-ledge.jpg)
![ledge-near](shots/grass-layer-ledge-near.jpg)
![road-2](shots/grass-layer-road-2.jpg)
![road-3](shots/grass-layer-road-3.jpg)
![eve-3](shots/grass-layer-eve-3.jpg)
![arch](shots/grass-layer-arch.jpg)

### My analysis, by species

- **`ledge-near`, 5 m.** This is grass: you can see individual leaves, bumps, dark lumens to the ground and light tips. Moss and lawn are not confused. The former layer next to it is a flat carpet. Grass green, gray coating of the 2 circle is not. The edge hangs tongues to 0,8 m, on the edge of the tongue - individual blades of grass. **What's wrong:** the light leaves are thin and yellow straw, between them is dark green. The original has the opposite: brushstrokes are green, between them is brown earth. Near the layer contrasts the original: the range of the view is higher by 41 %, the light quarter is brighter by the 21 %.
- **`ledge`, 14 m.** Edge torn and published: languages and notches on 0,3–0,8 m, no straight line on the edge. Tone is not one: light buds, dark dips. The color is green with yellow-green heaps, on average 6 % lighter than the original. **What's wrong:** the light buds go along a long line with a step of repetition - three similar through 4 m. The muffling removed the brightest, the rhythm remained and is visible to the one who is looking for it. Languages shorter and wider than the original strokes hanging at 0,5–1 m.
- **`road-2`.** On the ray under the tree are visible blades of grass and a ragged lower edge with tongues. **What's wrong:** at a sharp angle from the bottom of the leaves - a grid of thin bright straws in the dark, the original has solid green strokes there. On average, the illuminated grass is darker than the original at 20 %, as the previous layer (1,19). This stingray was not in the circle.
- **`road-3`.** The strip at the edge is yellow-green with dark lumens, the edge is torn; the tone is close to the original, at 7 % darker. **What's wrong:** the illuminated slope of the original is brighter and smoother in color: the light quarter is darker in our eyes 12 %. On the right, pointing towards the sun, a spot of straw.
- **`eve-3`, 17:30.** No glow: the illuminated spot is equal in brightness to the original (1,00), no silver. In the shade, the grass is dark, not black. **What's wrong:** in the shadows it is darker than the original 16 %.
- **`arch`.** There is no layer in the frame, as in the previous one: three frames coincide.

**Against the list of studies.** There are dark lights and light tips. Grass, not moss or lawn. The bottom edge is ripped out. Spots break one tone. At noon and in 17:30, the layer does not glow or blacken.  4 m repeat on `ledge` weakened but noticeable to those looking for.

### What else is wrong

1. **The hue of brightness is inverted.** The original has lighter green, darker brown; the layer has lighter leaves yellower (R / G higher by 4–5 %), darker lumens greener (below by 5–8 %). From here, "straw on dark greens" near. The multiplier on the channel doesn't rule this. Rules the shade inclination by brightness in the assembly: red, multiplied by (brightness / average)^−0,05, numberedly `ledge-near` grant 0,96 light quarter and 1,07 darkly 0,95 and 1,05. It's a new pen, not a middle correction, and it's not checked in the frame.
2. **Closer to the layer contrasts the original**:  `ledge-near` spread higher by 41 %, lighter leaves brighter by 21 %. The scattering indicator is selected with the original texel (1 cm); texel layer 1 mm close shows each blade of grass. On `ledge` and `road-3`, the range in the fencing.
3. **In the shadows, the layer is darker than the original 9–16 %** all-in; formerly 5–20 %.
4. **The illuminated `road-2` stingray is darker on 20 %**, layer-like. Not in the circle.
5. ** `ledge` and `road-3` 14 % brightness**: one amendment divides them equally, but does not. Cause unmeasured.
6. ** 4 m repetition** on the long edge of `ledge`: the lightest bump is muffled in the assembly, the rhythm of the light bumps remains. Remove it completely - this is another arrangement of bundles, that is, a new baking; not in the circle.
7. **Languages are shorter and wider than the original strokes, the leaves lie rather than hang.** It's the limit of view; hanging leaves - step 2, bundles.

###  1 and 2 Circles: Cause of Pallor and Trial

The numbers of this section are taken on a part of the band (122 061 pixel on `ledge`, 40 973 on `road-3`): Previous lane selection lost some shadow. They are comparable to each other, with a table of circles 3 - No.

| View, pixels | Set | Average R / G / B | Brightness | Scattering | Original/layer, R / G / B | Brightness | Scattering |
|---|---|---|---|---|---|---|---|
| `ledge`, 122 061 | original | 0,0531 / 0,0545 / 0,0134 | 0,0512 | 0,0415 | | | |
| | Current | 0,0490 / 0,0503 / 0,0110 | 0,0472 | 0,0236 | 1,083 / 1,083 / 1,222 | 1,085 | 1,756 |
| | circle 1 | 0,0541 / 0,0522 / 0,0181 | 0,0502 | 0,0456 | 0,981 / 1,043 / 0,740 | 1,021 | 0,911 |
| | **circle 2** | 0,0554 / 0,0579 / 0,0173 | 0,0544 | 0,0486 | 0,958 / 0,941 / 0,778 | 0,941 | 0,855 |
| | glitterless | 0,0455 / 0,0482 / 0,0107 | 0,0449 | 0,0371 | 1,167 / 1,131 / 1,260 | 1,141 | 1,118 |
| `road-3`, 40 973 | original | 0,0910 / 0,0868 / 0,0164 | 0,0826 | 0,0714 | | | |
| | Current | 0,0843 / 0,0828 / 0,0130 | 0,0781 | 0,0434 | 1,080 / 1,048 / 1,260 | 1,058 | 1,647 |
| | circle 1 | 0,0799 / 0,0748 / 0,0174 | 0,0717 | 0,0600 | 1,139 / 1,161 / 0,940 | 1,152 | 1,191 |
| | **circle 2** | 0,0715 / 0,0721 / 0,0144 | 0,0678 | 0,0521 | 1,273 / 1,205 / 1,140 | 1,219 | 1,370 |
| | glitterless | 0,0684 / 0,0682 / 0,0112 | 0,0641 | 0,0488 | 1,330 / 1,273 / 1,457 | 1,289 | 1,462 |
| two-sided, 163 034 | original | 0,0627 / 0,0626 / 0,0142 | 0,0591 | 0,0525 | | | |
| | Current | 0,0579 / 0,0585 / 0,0115 | 0,0550 | 0,0327 | 1,082 / 1,070 / 1,233 | 1,075 | 1,605 |
| | circle 1 | 0,0606 / 0,0579 / 0,0180 | 0,0556 | 0,0505 | 1,034 / 1,081 / 0,789 | 1,063 | 1,040 |
| | **circle 2** | 0,0595 / 0,0614 / 0,0165 | 0,0578 | 0,0498 | 1,053 / 1,019 / 0,857 | 1,023 | 1,054 |
| | glitterless | 0,0513 / 0,0532 / 0,0108 | 0,0497 | 0,0412 | 1,222 / 1,177 / 1,312 | 1,189 | 1,273 |

- **Circle 1.** Screen correction 1,03 / 1,04 / 1,02, spread indicator 1. Baked-color multipliers 5,40 / 5,82 / 2,80.
- **Circle 2.**  0,886 / 0,951 / 0,663 correction, 1,06 score, multipliers 4,89 / 5,27 / 1,87. Correction - the shade of the 1 circle on `ledge` and 0,895 on what will add linear mips and weaker AO.
- **Circle fences 2.** In two types together sustained: brightness 2 %, scatter 5 %. By species, no: on `ledge`, the layer is 6 % lighter than the original, on `road-3`, 18 % darker, and the scatter is lower by a factor of 27 %.

Light and shadow, brightness original / layer:

| Type | Circle 1: Light/shadow | Circle 2: Light/shadow | Sample without shine: light/shadow |
|---|---|---|---|
| `ledge` | 1,01 / 1,32 | 0,93 / 1,12 | 1,14 / 1,24 |
| `ledge-near` | 0,97 / 1,38 | 0,95 / 1,04 | 1,15 / 1,21 |
| `road-3` | 1,15 / 1,43 | 1,22 / 1,18 | 1,29 / 1,31 |
| `road-2` | 1,20 / 1,37 | 1,40 / 1,07 | 1,47 / 1,18 |
| `eve-3` | 0,84 / 1,30 | 0,80 / 1,16 | 1,22 / 1,30 |

 1 circle reveals four defects. The straw was read in large bright spots by hay and gave out a repetition. In the shadows, the layer was 1,3–1,4 times darker than the original. The blue channel was 27 % higher. The distant species were darker than the near ones.  2 circle reduced (straw dry grass less, etc. color to color green - 1,5 / 1,28 / 0,6 instead of 1,9 / 1,45 / 0,62), weakened AO, averaged mips in linear light, lengthened tongues and decreased blue in color on the 35 %.

The shadow has corrected: 1,04–1,18. The rest is not. The blue in the frame has not changed much (0,0181 → 0,0173 on `ledge`), although in texture it was a third less. The gap between `ledge` and `road-3` grew 13 up to 30 %. So the blue and brightness on the wall didn't come from the color of the texture.

Comparison of cards showed the difference: roughness of the former 0,945 layer with a spread of 0,02, the new 0,70, in grasses from the 0,44. Normals are the same in strength. Smooth blades of grass give a glare of the sky and the sun: it is white, so it raises blue, discolor the grass and depends on the angle between the sun, wall and camera.

**Testing.**  2 circle set with one edit: `--rough-floor .85`, roughness of 0,96 on average (set `rock-grass-2r`, color bytes per byte the same). On this sheet, the "new layer" is a 2 circle, not a circle 3:

![ 2 circle and sample without shine: ledge-near and eve-3](shots/grass-layer-gloss.jpg)

- Grass turned green, paleness and silvery spot in 17:30 gone.
- Blue on `ledge`: Original/Layer 1,26 – as much as the previous layer (1,22). The extra blue was glare.
- Illuminated grass in 17:30: from 0,80 to 1,22 – no glow.
- Without glare, the layer was darker than the original on all appearances: 1,14–1,29. The glare on the wall was about a fifth of the brightness, and the 2 circle correction, taken from `ledge`, subtracted it.

 3 Circle – This Sample with Recalculated Color Correction: [calibration](#colour-calibration).

## Bundles on the edge

2026-11-14,  2 [grass-studies](../../engine/2026-11-13-grass/README.md#6-a-way-for-us) step: test without engine edits. Bundles are theirs GLB, added by a layer of items set; grass layer, its place and rock maps untouched.  `rock-grass-tufts-2` set – a copy of `rock-grass-3` with beams in the pilot’s rectangle (`--rect 4,-1,5,0`).

**Outcome.** Two circles. Where the bundles stand, real leaves with a width of 1,5–3 cm on the stone hang from the end of the grass strip on the stone at 40–85 cm, with its shadow on the rock, without a line of roots; it is a dark green veil over the stone, not a stain. The idea of the place - the overgrown edge of the rock, the wild grass hangs on the stone - holds, and the edge is more alive than with a single layer of one. The grass hangs in heaps with intervals ([where](#the-veil-of-heaps-where-the-gaps-come-from)); by the decision of the user 2026-11-13 to match the strokes of the original is not necessary, and the disadvantage is no longer considered. **Open to the point:** the sun is greener than the yellow layer beneath them. Price in `road-3` frame - within noise.

**How to judge** —  [acceptance](../../engine/2026-11-13-grass/README.md#7-acceptance): is the plan and gamma preserved and has become more alive. The disadvantage of bundles is only one's own: cutouts, a line of roots, someone else's green against the layer, flickering, hanging in the air. Comparisons with the place and length of the original strokes from parsing removed.

Two questions are closed before the work in two frames: the normal vertices of their GLB reach the light as recorded; the alpha mask is drawn from one side — [ 4 study](../../engine/2026-11-13-grass/README.md#4-engine-capabilities).

### How the bundle is assembled

- **Cards** — [`grass_cards.py`](../../../scripts/content/mesh3d/blender/grass_cards.py), Blender 5.2 without window on Mac, Cycles, orthogonal camera side. Picture - fan of individual blades of grass `grass_medium_01` (the same scan from which the layer is baked). Grass scan - tape 9 cm; each is taken one and enlarged whole to a 20–95 cm sheet, so that its width grows to 1,5–3,4 cm, like the original smear. On a 10–30 card of grass grass; the back in the fan is darker (0,6), straw — 5 %. Eleven pictures: long 37,5 × 100 cm medium 37,5 × 70 cm, short and standing 50 × 50 cm.
- **atlas** — [`landscape_grass_tufts.py`](../../../scripts/content/landscape_grass_tufts.py): one, 2048 px, 1024 px per metre, DXT5 with mips, one material `OWN_LANDSCAPE_GRASS_TUFTS`.
  - **Root-to-tip blackout** coloured = 0,6 + 0,4 × (share of height)^1,5, full brightness with 0,75 height of the longest sheet next to. The 0,6 floor is higher than the layer (0,22): the root of the hanging beam lies on the illuminated layer and should not draw a line along it. Straw root scan on 0,85 repainted in leaf color.
  - **Colour** channeled to the middle color of the layer on which the beam stands (0,0899 / 0,0957 / 0,0111 from `grass-layer.json` set `rock-grass-3`): layer calibration goes to the beams without its own. Tip average 0,107 / 0,114 / 0,014, roots 0,086 / 0,082 / 0,010.
  - **alpha** — texel coverage, each meep averages it ([`glb_cards.py`](../../../scripts/content/glb_cards.py)): 0,1683 coverage on all 12 meeps, diffuse transparency of the engine keeps a fraction of grass at any distance.
  - **ORM:**  0,92 roughness, weak AO at root (0,7), no metal.
- **Mesh.** Hanging card - a ribbon of three quadrilaterals: comes out of the rock at the root, bends and hangs along the rock in 5–10 cm from it. Standing - two quadrilaterals between "up the slope and" from "the rock". Each card is written on both sides (the engine draws one), the normals of the parties are the same.
- **Normal peaks** — 0,75 general direction from "the rock and upwards" (0; 0,45; 0,9 in the beam axes) and 0,25 of their normal card. Cards, rotated differently, are illuminated equally and close to the layer below them; sideways.
- **Forms**, each in two sizes (1,0 and 0,7 – the layer of objects does not have scale), all of which are in the same size 10 GLB:

| Form | Cards | Triangles | Hangs, cm | Where is it |
|---|---|---|---|---|
| `LONG` | 4 hanging, beam width 80 cm | 48 | 86 / 60 | strip-end |
| `MID` | 4 hanging, 80 cm | 48 | 56 / 39 | end of lane, lane |
| `WISP` | 2 hanging | 24 | 86 / 60 | end of the strip, individual strands |
| `DROOP` | 3 short-hanging | 36 | 36 / 25 | end of lane, inflection, lane |
| `CLUMP` | 3 standing | 24 | — | ledge overflex, strip, foot |

### How arranged

[`landscape_tuft_spots.py`](../../../scripts/content/world/landscape_tuft_spots.py) near `landscape_rock_spots.py`; writes a layer of objects `vobs.d/landscape-grass-tufts.json`, collisions in the beams are not.

- **Where the strip ends.** Script repeats arithmetic `projectionFringe` shader on points scattered on triangles of the base bands (60 on m² through 13 cm): limitation v, hash, noise and wandering border - the same numbers. So the `t` point is equal to the `t` pixel: up to 0 is a solid grass  0 to 1 – the zone where the layer thins, above 1 – stone. The shader boundary is repeated exactly, along with its wandering. **Not repeated** A layer height map that decides which thinning zone texel is grass: the root can stand on a bare texel. The roots are put at `t` from 0,15 to 0,6, where the grass is occupied by 40–85 % of texels, and the root of the beam is wider than the language of the layer: bundles growing from bare stone, I did not find in the frames.
- **Four people**, all with seed the (same base gives the same places):
  - end of the band - roots in the radiation zone, clusters with intervals in noise with a wave of 3,3 m, the step between the beams from 50 cm; leaves hang from there on the rest of the zone and stone;
  - inflection - in 3–16 cm below the upper rib of the strip where the wall meets the ground above it: standing and short grass above the edge;
  - stripe - rarely over solid grass, step from 100 cm;
  - foot - a rare standing grass in a strip at the foot of the wall.
- **Orientation.** "Down on the surface" - the force of gravity placed in the plane of the triangle, a quarter - the direction of growth v; on the surface of the 20° position, only v. The hanging beam aims at the rock found on 0,7 of its length below (a cloud of cliff and earth points via 9 cm), and so follows the fracture between the triangles. If the rock there turns more than on 40°, the tip would hang in the air further than 35 cm or drown deeper than 6 cm - the beam gives way to the shape shorter. The random turn of the beam in the plane of the rock - up to ±14°. 55 % full size, the rest of the 0,7. On the ground (normal is steeper than 0,8 up) nothing hangs, there is only one `CLUMP`; there are no standing walls (below 0,5) except inflection.

### Figures

Pilot's rectangle 876 of triangles of stripes (842 `NW_NATURE_STEIN_02`, 34 `_04`), 4083 m²; stripe 671 m², thinning-zone 960 m², upper rib 300 m.

| | Circle 1 | Circle 2 |
|---|---|---|
| Bundles | 2228 | **1848** |
| of them: end of the lane / inflection / strip / foot | 1533 / 378 / 303 / 14 | 1130 / 385 / 320 / 13 |
| Triangles in a rectangle | 75 496 | **68 340** (average 37 per beam) |
| Color atlas, 2048 px DXT5 with mipes | 5,33 MiB | 5,33 MiB |
| ORM satin | 0,17 MiB | 0,17 MiB |
| 10 GLB | 44 quib | 48 quib |
| Layer of objects | 0,52 MiB | 0,43 MiB |
| Dial on Disk (`rock-grass-3` — 85,4 MiB) | 91,5 MiB | **91,4 MiB** |

**Cost.** Place `rock` test bench (`road-3`), as in the tables above: RTX 3080, 1920×1080, without screen `gq quiet`, median `gpu_ns` per 8 s (1028–1038 frames), two runs interspersed. MS:

| Passage | `rock-grass-3` | `rock-grass-tufts-2` |
|---|---|---|
| Frame | 2,540; 2,662 | 2,640; 2,597 |
| `GBuffer` | 0,386; 0,392 | 0,403; 0,398 |
| `VSM-rendering` (shadow) | 0,261; 0,262 | 0,269; 0,267 |
| `VSM-visibility` | 0,097; 0,105 | 0,108; 0,103 |
| `VSM-pages` | 0,082; 0,083 | 0,085; 0,084 |
| `DirectSunLight-VSM` | 0,279; 0,289 | 0,285; 0,281 |

- G-buffer: +0,006–0,017 ms (+2–4 %). Shadows: +0,005–0,008 ms (+2–3 %). The rest and the whole frame - in the noise of repetitions (2,54–2,66 ms).
- Drawing challenges in G buffer 12 in both sets: beam repeats go one challenge to the next. Game magazine: `vob layer … applied added=1848`.
- Disclaimer: in `road-3`, the beams occupy about 1,3 % of the pixels. The price of the frame, where the bundles are close to the camera, is not removed.

### Beam frames

Ryzen, 2560×1440, binary, [`landscape-rock-material.bench`](../../../scripts/bench/landscape-rock-material.bench). In each sheet on top, the whole frame with the cutout frame, at the bottom of the cutout 1:1: "original | layer (`rock-grass-3`) | layer and beams (`rock-grass-tufts-2`)".

![ledge](shots/grass-tufts-ledge.jpg)
![ledge-near](shots/grass-tufts-ledge-near.jpg)
![road-2](shots/grass-tufts-road-2.jpg)
![road-3](shots/grass-tufts-road-3.jpg)
![eve-3](shots/grass-tufts-eve-3.jpg)

Clip of the `walk-rock` pass, left layer, right layer and beams, 3840×1080, 30 fps, 15,7 s – outside git: `~/.local/share/gothic-ai/content-sources/landscape-probe/work/grass-tufts/walk-rock-layer-tufts.mp4` (85 MB). No captions in the frame: local ffmpeg has no text filter.

### My bundle analysis, by species

- **`ledge`, 14 m.** From the end of the lower strip on the stone hangs a dark green veil of leaves on 40–80 cm: solid along the left half, on the right - in separate heaps. Read leaves over stone, not spots. At the inflection of the upper ledge against the sky stand 5–6 small bushes at 15 m. On the right, the veil goes in heaps with intervals of meters - as wild grass grows. **What better way:** the silhouette on the inflection is modest, the heaps there can be made fuller.
- **`ledge-near`, 5 m.** Real leaves with a width of 1,5–3 cm hang from the end of the strip, from them on the rock shadows in the shape of leaves. There is no wedge at the root and the root line; the bundles look like the same grass as the layer, only longer. The veil covers the left 40–45 % edge in the frame; at 4 m on the right there are no hanging bundles, there the edge holds a layer with its tongues. I didn’t find my flaws in this form.
- **`road-2`.** At the end of the strip hang leaves, at the inflection are bushes: against the shade of the tree at the edge appeared a silhouette of grass. Reads in grass.
- **`road-3`.** On the top right, the bundles hang on a lit rock, clearly leaves. There's little change going on. **What's wrong:** the sun is a yellow-straw layer under them (an open lack of the 1 stage), the beams are green - the shade is visible.
- **`eve-3`, 17:30.** In the shadow of the bundles are the dark, hanging leaves on the top right. There are no inverted light sides.
- **clip.** The beams in the frame are only the first 3 s, in upper left corner: the traffic check is weak. On three frames in a row (88–90) the leaves stand still, do not pop out or thin out. Flickering on the pixels of the grass angle 600×300 for frames 60–100 (average second brightness difference): the 0,0519 layer, with 0,0506 beams - the beams did not add it.
- **Hanging and sinking.** I didn't find anyone hanging in the air on the footage. The drowned tips in the frames can not be seen; the rule of placement limits their 6 cm.

**Color of bundles against layer** — average R / G / B of the pixels of the beams and the intact layer band in the same frame, linear RGB:

| Type | Bundles | A layer next to |
|---|---|---|
| `ledge` | 0,065 / 0,066 / 0,017 | 0,067 / 0,068 / 0,015 |
| `ledge-near` | 0,064 / 0,065 / 0,014 | 0,077 / 0,073 / 0,014 |
| `road-2` | 0,109 / 0,104 / 0,022 | 0,082 / 0,072 / 0,018 |
| `road-3` | 0,107 / 0,103 / 0,022 | 0,125 / 0,088 / 0,026 |
| `eve-3` | 0,076 / 0,064 / 0,021 | 0,088 / 0,063 / 0,018 |

- **Brightness** lens-to-layer: `ledge` −3 %, `ledge-near` −12 %, `road-3` +7 %, `eve-3` −2 %, `road-2` +41 %. On `road-2`, the comparison is rough: the beams are at the inflection and end of the band in the sun, and the stripe lies on the slope, which is darker than the original on the layer 20 %. I didn't understand the reason.
- **The shade.** The red is the same as the green and the red are the same (0,98–1,05). On the road, the beams have red equal to green (1,04–1,05), the illuminated layer has red higher by 14–42 %: the layer turns yellow in the sun, there are no beams, and on `road-2` and `road-3` it is visible to the eye. I did not reduce the bundles to the yellow layer: this would consolidate the lack of a layer.

### The veil of heaps: where the gaps come from

Measured by placement, not by guesswork. The candidate at the end of the band is accepted with a chance on the noise of the bunches: 0 below 0,38, 1 above 0,60, wave 3,3 m. The noise in the root area is distributed as follows: 5 / 25 / 50 / 75 / 95 percentile — 0,251 / 0,381 / 0,486 / 0,614 / 0,756.

-  **24,8 % root-zone chance zero** has a medium chance 0,497. The window is conceived as "heaps with gaps" and leaves without hanging bundles a quarter edge, spots wide in a wave of noise.
- On the rectangle, the end beam of the band is in 40 / 60 / 100 cm y 68,3 / 80,0 / 88,3 % root zone on the walls any hanging (bundle - at the end of the wall 69,9 / 83,4 / 93,9 %).
- In front of the `ledge-near` camera on the bottom wall of the 1–2 beam per meter, except for the segment from +1 to +5 m to the right: there is no one.

**It's not considered a disadvantage** (solution of the user 2026-11-13): grass in clusters with intervals does not contradict the plan, and you do not need to adjust the veil to the strokes of the original. The circle of edits is not spent on this, the frames were not reshooted.

**If the placement is affected for another reason,** gaps can be softened without fitting to the original: lower the noise window to 0,22–0,42 (zero chance in 2,8 % zone, average 0,85) and lead the noise beam length - long in a bunch, short in between - rather than its presence. The end-band beams will be larger than 1130, compared to the average odds - up to 1,7 times; to stay on budget, thin the strip or expand the step.

###  1 beam circle: dark wedges

The first round cards were whole bundles of scans stretched to 0,5–1 m. Hundreds of their blades of grass remained 5 mm wide: at the root they merged into an opaque dark wedge, below they crumbled into grain under scattered transparency. The blackout floor was 0,4. In the footage, the beams came out in dark wedges 0,028 / 0,030 / 0,012 against 0,070 / 0,070 / 0,013 near the layer is 2,4 times darker.  2 circle changed the pictures themselves (individual blades of grass width with a swab of the original), raised the floor to 0,6, expanded `LONG` and `MID` to 80 cm and removed standing bushes from the walls.

### What's wrong with the bundles

**Taken off the list** after the user's decision 2026-11-13 (spirit, concept and gamma, not the small details of the original): "the veil is uneven" - the bundles are not everywhere where the brushstrokes of the original hang. It was a comparison to the site of strokes, not a lack of bundles.

Open to the point:

1. **The shade in the sun:** green, the layer beneath them is thatched (`road-2`, `road-3`). Looks fresh long leaves over dried short grass, not cutouts, but the difference is visible. The gamma of the original (dark greens, yellow-green illuminated leaves) is closer to the bundles. Treated from the layer (tilt of hue in brightness, [point 1 stage 1](#what-else-is-wrong)); it wasn't spent on a bunch of beams.
2. ** `walk-rock` clip barely sees bundles.** Movement and flickering near should be judged by the passage along the ledge; there is no such clip in the script.
3. **The price is not taken off**, only `road-3`.
4. **Every beam is an object of the world.** 1848 pilot's rectangle; it doesn't scale to the island, it's a step B instance system5.

How to improve the plan when the arrangement or shape will touch:

- **A bunch full of inflections.** Now 385 beams on the 300 m rib height 25–50 cm; these are rare bushes, not overgrown edges.
- **Length in clusters:** long leaves in the middle of the heap, short at the edges and between the heaps ([higher](#the-veil-of-heaps-where-the-gaps-come-from)). A mixture of long and short forms is already there, but length chooses chance, not place in a bunch.
- **Dry stems:** now it's 5 percent of grass on cards; there is no separate shape with sticking dry stems.

## Projected rock candidate v2 (#2761)

Staging only. The [joint pilot](#joint-pilot-2764) ruled out rollout. The local package is
`.bench-out/relief/candidate/`. It has no installation or acceptance decision.
All three pilot keys (`NW_NATURE_STEIN_02/03/04.TGA`) share the same maps,
world origin, period and height parameters. No geometry or collision data changes.

Goal: reduce repeated horizontal blocks without losing the close cracks, the
warm grey-brown palette or the outline. Check the same wall in direct and low
sun, the edge under the grass, the distant ledge and the bandit camp arch.

Use the 4K [Poly Haven marble_cliff_03](https://polyhaven.com/a/marble_cliff_03)
scan (CC0), including diffuse, OpenGL normal, ARM and displacement. The reference
albedo is the colour-matched 4K DDS from the [material probe](layers-probe.md).
Keep both inputs and generated DDS outside Git.

```sh
uv run --no-project --with numpy --with scipy --with pillow python scripts/content/rock_relief.py \
  "$SCAN_DIR" "$PILOT_ALBEDO_DDS" "$NEW_OUTPUT"
```

A 5.75 m scan repeats twice per axis over 11.5 m, preserving 1.404 mm per
texel at 8192². The material contract gives each map a single period. A tint
alone would leave identical cracks every 5.75 m. Two periodic shears shift
the beds along and across the grain with no random per-face choices. The
same coordinates drive all maps and the Jacobian transforms the tangent slopes.
The deformations preserve area, keep horizontal beds and wrap at 11.5 m.

- Broad weathering varies linear RGB and roughness over metre scales.
- Geometry uses the 1st–99th percentile range of the scan height, filtered
  with a 6 mm Gaussian and packed in ORM alpha. The range is 24 cm, centered at 0.5.
- DXT5nm combines the filtered height gradient in physical units with the scan's
  high-frequency slope residual. The smooth surface used by the resolve shader
  still needs the broad slope for lighting after geometry fades.

The candidate uses existing SDK fields. A longer variation period costs
four times as many texels. The three 14-level DDS files total 213.3 MiB.
Encoding block rows in stripes bounds temporary palette memory. A 256²
control produced identical bytes for BC1, DXT5nm and BC3 with linear alpha.
Mean decoded RGB (8-bit, 1024² preview) was 96.25/83.19/58.26 versus
96.30/83.18/58.20 in the reference. On the height preview the correlation
at the old 5.75 m period fell from 1 to 0.409 horizontally and 0.126
vertically. Mean absolute differences across the wrap were 2.24/1.83
levels versus 2.32/2.44 between interior neighbours.

**In-game handoff.** The same #2760 executable in full projection mode
rendered both packages at 2560×1440 with TAA and confirmed the candidate
loaded all three 8K maps. Local pairs live under `.bench-out/relief/`
(`day-*-pair.jpg` and `low-*-pair.jpg`, reference left, candidate right).
The road wall, ledge and arch use the [rock route](../../../scripts/bench/landscape-rock-material.bench)
waypoints at 12:00 and 17:30. Repeated cracks are less regular on the
ledge. The silhouette of the arch is intact and small fractures remain
visible under the grass. In the close crop mean RGB changed from
76/66/49 to 80/69/51 at noon and from 66/71/71 to 66/71/71 at low sun.
No background leak was visible through the projected wall on the oblique
view. A dark line along the separate ground material and triangular shadows
remain visible on the road wall. Check that boundary during integration.
This comparison does not establish a performance budget or user acceptance.

Candidate v2 SHA-256, in albedo, normal and ORM order:

```
d054d12c004de8c237bc4d55eda9aa2ffbf2c0662799b0d92217f948c81c24a9
0a14eadc2da3abf0466e70162c99043b3b56307a96c99ab04089cd47b6d07f6d
d95f145d17bcf252e67d49058707921728ad65629737d7474d6fcabf282915cf
```

## Joint pilot (#2764)

**Keep the installed rock materials.** The 4K projection comparison exceeded
the GPU budget on two views. The [later 8K comparison](#optimized-8k-comparison-2857) missed the slide target.
A dark line also appears at the road where displaced stone
meets flat soil. Keep projected relief available for explicit static
material records only. No package was installed and no owner acceptance
or manifest change was recorded.

### Comparison and rollback

Use the original NEWWORLD triangles, Vulkan, TAA, 2560×1440, landscape
blend, grass level 2, automatic grass assignment off and displacement on.
Both runs used the #2763 executable. The control copies the installed
overlay's six `NW_NATURE_` entries and their maps, leaving the original
game's three rock textures in place. The candidate adds only the three
v2 records above, with the existing 4 m grass fringe on 02 and 04.
Both roots omit unrelated content. No mesh replacements or scattered
tufts were added.

Start the game with the candidate content root, then restart with the
saved control root. This exercised rollback. The log showed nine entries
and three 8192² rock textures followed by six entries and no 8K rock
loads. Both routes finished. Peak device use was 4215 and 4002 MiB
respectively. These functional runs do not establish frame costs.

Use [the rock route](../../../scripts/bench/landscape-rock-material.bench)
at noon with seed 73013. Local captures are in
`.bench-out/relief/{live2764,pilot2764}` with the route in `pilot.bench`
one directory above. In the paired previews the control is on the left.

- Road views 2 and 3 lose the mirrored pattern and keep fine cracks in
  oblique light. The candidate is lighter and less mottled. There is a
  dark contact line at the foot of the wall even with terrain blending.
- From the near ledge slide 302 cm along X in 3 s, keeping the viewing
  direction fixed. The start, middle and end frames retain the grass edge
  and rock layers. A triangular shadow remains on the grass. The #2762
  out-and-back flight also crossed the 8–16 m fade without an obvious
  pattern change in the sampled frames. These samples cannot exclude
  brief shimmer. The distant ledge has less conspicuous repetition.
- The arch keeps its opening and outline. The large rock to the right
  also changes appearance. No broad highlight flash was apparent.
- Outside the tuning area, use `goto pos 23244 997.9 -10263.6` and
  `cam at 23244 1150 -10264 23469 1129 -10208` in the valley near Xardas.
  The very close shaded wall resolves fractures in place of blurred
  bands. Foliage partly obscures it. At 17:30 shadows limit the highlight
  check. [City road view 4](../../../scripts/bench/landscape-pilot.bench)
  at the same hour retains the distant skyline.

### Budget and scope

The [exclusive RTX 3080 comparison](../../../docs/own-content-textures.md#rock-projection-cost)
isolated projection on the same 4K material at 5.75 m per repeat. It
measures the technique before the 8K package and fringe changes. The
reference uses projected height with UV shading. The limit is +0.20 ms
for the median per-frame sum of displacement and resolve passes on
**each** view. Positive headroom means time left before 8.33 ms.

| View | Surface delta (ms) | Full GPU p50 / p95 (ms) | p95 headroom (ms) |
|---|---:|---:|---:|
| Road | +0.151 | 7.575 / 7.775 | +0.555 |
| Ledge | +0.293 | 7.669 / 8.054 | +0.276 |
| Slide | +0.282 | 8.004 / 8.340 | −0.010 |

Keep the existing boulders and cave interiors. Neither has a dedicated
acceptance pass. Retain layered ground and ruts without displacement,
authored UV on paving and masonry, compatible POM on trim, and local UV on
props and characters. See the [surface matrix](../../../docs/own-content-textures.md#choosing-relief-by-surface).
The temporary routing controls stayed outside the shipped sources. No
screen-space displacement pass or player algorithm selector was added.
Reconsider rock rollout when the edge is sealed and all three views meet
the surface budget with stable lighting in motion.

## Optimized 8K comparison (#2857)

**Keep the installed set.** After #2855 and #2856, two views meet the
+0.20 ms surface limit. The slide exceeds it by 0.0362 ms. The full
GPU frame at p95 on that view exceeds 8.33 ms by 0.5092 ms.

### Method

One benchmark build from `2636c779a` with a temporary shading control,
one exclusive RTX 3080 booking, Vulkan, TAA, 2560×1440. Both modes use
the same nine-entry pilot package on original NEWWORLD geometry, noon,
seed 73013, landscape blending, grass level 2, automatic grass assignment
off, visibility tile binning on and POM off. The logs confirm all three
8192² maps in each run. Both use a shared 11.5 m world height field,
24 cm range, center 0.5, subdivision cap 8 and the 4 m fringe on 02 and 04.
Both keep the projected tile classification. A uses mesh UV scale 2/2/1
for rock albedo, normal and ORM. B projects all three maps. Only the
benchmark copy contained the switch.

Use [the rock views](../../../scripts/bench/perf-rock.bench) with 20 s
warm-up and a 5 s sample at each static view. After the ledge, shift the
camera and target 2 cm along X, settle for 590 ms, then slide both 3 m
along X over 5 s. The oblique and out-and-back fade captures follow the
timed segments. Local artifacts are under `.bench-out/relief/` in
`uv2857`, `tri2857` and `route2857.bench`.

### Results

All times in ms. For each completed frame with valid GPU timestamps,
sum every `VisBuffer-Disp*` and `VisBuffer-Resolve*` duration, then take
the median of those sums. Delta is B minus A before rounding. Headroom
is 8.33 minus full GPU p95. Peak device use across the whole run was
4059 MiB in A and 3937 MiB in B.

| View | Mode | Frames | Surface | Delta | GPU p50 | GPU p95 | Headroom |
|---|---|---:|---:|---:|---:|---:|---:|
| Road | A | 642 | 1.17555 | — | 7.52435 | 7.79976 | +0.53024 |
| Road | B | 614 | 1.31493 | +0.13938 | 7.93934 | 8.19786 | +0.13214 |
| Ledge | A | 641 | 1.44083 | — | 7.62358 | 7.87955 | +0.45045 |
| Ledge | B | 613 | 1.57389 | +0.13306 | 7.95251 | 8.20224 | +0.12776 |
| Slide | A | 641 | 1.41651 | — | 7.51421 | 7.99338 | +0.33662 |
| Slide | B | 586 | 1.65274 | +0.23622 | 8.25906 | 8.83924 | −0.50924 |

Grouping by elapsed second from the first sampled slide frame gives
surface deltas of +0.208, +0.236, +0.218, +0.254 and +0.281 ms. In the
last second the median resolve delta reaches +0.285 ms. Displacement
medians differ by less than 0.003 ms in every interval. These are
time windows with different frame counts, not paired pixels. Investigate
resolve near the end of the slide first. The full-frame difference
also includes unrelated passes. One ordered pair cannot isolate the
effect of each optimization. The earlier 4K run used different maps,
routing and fringe settings and cannot serve as this run's baseline.

Compared with the #2764 captures, fine cracks and the grass boundary
remain visible at the ledge and slide end. No new opening is apparent
at the oblique angle. The known triangular shadow on the grass remains.
The narrow dark contact with soil is still visible along the road.
Samples near 8, 12 and 16 m in both directions agree with the #2762
pattern and band placement. Still frames cannot rule out transient
shimmer. No installed asset or acceptance status changed.

## Shared projection gradients (#2857)

**All three views meet the +0.20 ms surface limit.** Keep the installed
materials. The road contact still needs work and the full GPU frame on
the slide exceeds 8.33 ms at p95 in both modes.

The projected resolve now computes the original position and its two
gradients once for the grass boundary and rock maps. The heavy shader
with all maps emits three matrix-vector products for the base triangle
in SPIR-V, down from six. This count does not predict driver timings.

One build from `0f15e2c88` plus this change and a temporary UV control
ran A then B in one exclusive RTX 3080 session. We repeated the
[8K protocol](#optimized-8k-comparison-2857) on original NEWWORLD geometry
with the same route, warm-up, noon light, Vulkan, TAA and 2560×1440.
Both modes used 8192² albedo, normal and ORM, 11.5 m repeat, 24 cm height
range centered at 0.5, subdivision cap 8 and 4 m grass fringe on 02 and 04.
Only shading changed from mesh UV (A) to world projection (B).
Peak device use was 4025 MiB for A and 4015 MiB for B.

Times in ms. Surface is the median of per-frame sums of all
`VisBuffer-Disp*` and `VisBuffer-Resolve*` passes on valid frames.
Delta uses unrounded medians within this pair. Headroom is 8.33 minus
full GPU p95.

| View | Mode | Frames | Surface | Delta | GPU p50 | GPU p95 | Headroom |
|---|---|---:|---:|---:|---:|---:|---:|
| Road | A | 618 | 1.18170 | — | 7.88891 | 8.10506 | +0.22494 |
| Road | B | 605 | 1.24928 | +0.06758 | 8.00563 | 8.25487 | +0.07513 |
| Ledge | A | 619 | 1.47258 | — | 7.88096 | 8.13097 | +0.19903 |
| Ledge | B | 611 | 1.63533 | +0.16275 | 7.89805 | 8.25874 | +0.07126 |
| Slide | A | 601 | 1.44323 | — | 8.10707 | 8.36787 | −0.03787 |
| Slide | B | 586 | 1.60682 | +0.16358 | 8.34474 | 8.65286 | −0.32286 |

The five one-second slide windows added 0.161, 0.152, 0.146, 0.177
and 0.188 ms to surface time. Resolve accounts for most of the gap.
The UV baseline also changed between sessions, so the two series cannot
isolate the speedup from reusing gradients.

Against the prior projected captures, cracks and the grass edge stay
in place at the ledge and slide end. The oblique edge shows no new gap.
The triangular shadow on the grass and dark line along the road remain.
The outward and return samples at 8, 12 and 16 m match the earlier fade
pattern. Still frames cannot exclude brief shimmer. The comparison
control stayed outside the product. Local captures and profiles are in
`.bench-out/relief/{uvgrad,trigrad}` alongside `route2857.bench`.
