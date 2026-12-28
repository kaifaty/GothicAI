# How do we make it and how do we make it

Study to Steps B3 (grass on the edge of the rocks) and B5 (vegetation) [landscape-plan](../../../docs/landscape-plan.md). The user asked him for 2026-11-13, after the first frames of [edge-leaf](../../content/2026-11-landscape-pilot/b3-rock-material.md#2-task-what-happened): the layer works, but looks flat light carpet.

**State (2026-11-13):** three search branches are finished, raw notes are in [`research/`](research/README.md).  Ghost of Tsushima grass report and Horizon light slides are not read by the source: everything about them is taken from retelling and tagged. The way below is a suggestion. The 1 step has passed three circles: the layer is baked with 3D grass, reads with grass with a torn edge, leaves are matte, color and scatter in the fences on both types; near the light leaves are yellower and brighter than the original strokes, the repetition of 4 m is weakened, but visible. Acceptance – for the host and user — [came out](../../content/2026-11-landscape-pilot/b3-rock-material.md#grass-layer-material-with-depth). The 2 step is made by a two-circle breakdown (2026-11-14): 1848 bundles in the pilot's rectangle hang from the end of the grass strip in heaps and read by wild grass over a rock; open shade in the sun - bundles are greener than the yellowed layer — [came out](../../content/2026-11-landscape-pilot/b3-rock-material.md#bundles-on-the-edge). From the 3 stage, a shader half (2026-11-14) is made: wind in the tops and light through the sheet of the material with the `foliage` field, the first consumer is the same beams; with 14 m between gusts, the movement is barely visible — [came out](../2026-11-14-living-foliage/README.md#outcome). Photos, camera ring and ground tint not started.

## Summary

1. **The volume of grass is primarily color, not geometry.** Four things give almost everything, and three of them are almost free: root-to-top dimming with color spread over the bundles; grass-colour; smooth-out; sunlight.
2. **Our layer is flat for obvious reasons.** The scan of grass is shot without shadows: there are no dark gaps between the blades of grass, which the original artist painted directly in the texture. We adjusted the average brightness and lost the contrast.
3. **A flat layer can be made deeper, but the edge and silhouette without geometry can not be obtained.** You need real beams on the edge of the ledge.
4. **The beams on the edge can be tried without the engine edits:** normals and darkening at the root are baked into the model itself and its texture.
5. **Meadows are a separate system** (step5): individual blades of grass around the chamber, which become smaller and wider with distance. Shadows of the grass are almost all games are not counted.

## 1. Reference

### Real grass

| What | Figures | Wherefore |
|---|---|---|
| Grassland under sheep | height 4–5 cm, 1 900–3 400 plants per m² | [standard-note](research/grass_reference_assets.md) |
| Hedgehog team (kidneys) | sheet 20–50 cm, width up to 1,5 cm | there |
| Meadow mint | sheet to 20 cm, 3–5 mm | there |
| Oatmeal | sheet 0,6–1,4 mm like a needle | there |
| Short-sided (dry slopes) | 70–120 cm | there |
| Color of live grass | near 0,14 / 0,16 / 0,07 in linear RGB; the general table gives 0,16–0,25, but it also counts the range that is invisible to the eye | [note](research/grass_shading_lighting.md) |

Games draw an order of magnitude less than it grows: the density depicts the bundles, the width of the blades of grass and the color of the earth below them.

What the search did not find: the size of the edge of the turf on the cliff (how much it hangs, how long the leaves hang), the proportion of bare earth and dry grass, the measured color of dry grass.

### Original grass

- **Painted in the texture of the rock.** `NW_NATURE_STEIN_02/04` they carry grass in the upper strip of the sweep (20–40 % height), and `_04` also at the foot of the sweep. Dark gaps between blades of grass and light tips are painted in color.
- **Beams-objects.** `NW_NATURE_GRASSGROUP_01` — 688  40 triangles for the entire island; fern carpets – 637 pieces on 306–612 triangles. Total plants, grasses and fern 2 479 items ([census](../2026-11-12-world-detail/research/world_census.md)).
- **Earth.** Grass in the meadows - texture `NW_NATURE_SWEETGRASS_01` 512 px, about 100 pixels per meter.

## 2. What's the volume

By decreasing returns on price. Order - the judgment of practitioners, there are no measurements "how much volume each reception gives".

| № | Reception | What gives | How do they do | Geometry is needed |
|---|---|---|---|---|
| 1 | Root to top dimming and bundle spread | depth-mark; the field ceases to be monochromatic | AMD: brightness = (share of height)^1,5, root black. The darkening is removed in the distance, otherwise the field is dirty. Height, color and inclination are common at (the beam Voronoy cell) | stainless |
| 2 | The base color from the ground, the far ground - to the top color | there is no line at the root and no ring where the grass ends | Witcher 3: map of the color of the earth from above, stronger at the root and in the distance | yes |
| 3 | Smoothed normals | the beam is lit as a single mass, not as a noise of light and black cards | AMD: 75 % "up," 25 % normal. Horizon: normal to the camera. Away, the normal of the earth | yes |
| 4 | Light against the sun | grass sunset | Crysis: (gaze from the sun)^4 plus soft light from the inside out, on the thickness map 128×128 | yes |
| 5 | Wind waves | the field reads as a volume in motion | gust - wave tens of meters slower than 1 Hz, plus the jitter of 1–2 Hz with its phase at the blade of grass; it's bent up, the root is | yes |
| 6 | Less grass in the distance, but wider | eye density doesn't fall | AMD: from 32 to 2 grass blades per cell, width ×32/number | yes |
| 7 | Grass shadows | few | cut first: Horizon - only two close cascades and simplified mixes; Tsushima — screen-shades;  RDR2 is a separate setting | — |

Grass should **receive** shade from trees and rocks: it is cheap and mandatory.

For **flat-layer** without geometry, only color techniques work: dark contrasting color with slits, a shading map, large hue noise and dry spots, a transition to stone in height, fuzzy glare (Tsushima so does moss). At a sharp angle and on the silhouette, the layer is still flat.

## 3. What the grass is made of

| Approach | Figures | Where's good | Where it's bad |
|---|---|---|---|
| Card-bundle-mash | Horizon: 20–36 triangles near, 10–18 further; map-transparency 256×128 | view from the side and bottom: edges, sides, feet | top view: planes visible; translucent |
| Separate blades of grass | 6–9 grass-triangle; open implementations of the 400 perm cell-wise 5 m; 400–900 thousands of grass grass were on the 2013 graphics card of the year | grassland underfoot, top view | blade of grass thinner than a pixel flickers - in the distance it is replaced by a flat |
| Flat layer of material | — | far-away | silhouette |
| Long-range replacement | grass-colour;  Skyrim modes have a separate simplified layer that costs up to 20 frames per second | grass-ring | — |

How games wear the edge of the cliff is not described anywhere: no source.

## 4. Engine capabilities

 [audit](../2026-11-12-world-detail/research/engine_audit.md) and step B operation3.

- **There is:** repeats of one mesh are drawn by one indirect call; transparency on the threshold, in their GLB - with smoothing over time; shadowing; grass layer in rock material (field `fringe`); layering `vobs.d`.
- **No:** grass systems (ring at the camera, levels of detail, fading), wind in the tops (there is only the inclination of the whole object, considered on the processor), lumen, its model of light for foliage.
- **Price of the item:** every supplement is a complete object of the world. Hundreds of beams to sample will pass, hundreds of thousands - no.
- **Checked framed (2026-11-13,**  `glb-probe-1` set from [`own_glb_probe.py`](../../../scripts/content/own_glb_probe.py), script [`own-glb-probe.bench`](../../../scripts/bench/own-glb-probe.bench), Ryzen, 2560×1440**):**
  - **Norms of the tops of their GLB reach the light as recorded.** Five identical panels of the upper row stand in the same plane facing the camera and differ only in normals: to the camera, up, down, from the camera, from bottom to bottom - from top to top. At noon, the panel with normals up is light, "to the camera" is dim, "down" and "from the camera" is dark, the fifth is the transition from the dark bottom to the light top.  17:30 picture is the same with adjustment for low sun. So the tilt of the normal beam up and out is baked into the model and works.
  - **The alpha mask is painted on one side.** All five of the top row panels are missing. In the lower row in front are "seen wound to the" camera "and both"sides, behind "- wound from the camera" "and both sides". So the grass card needs both sides of the model: a second winding with the same normals, twice as many triangles.
  - **Transparency at the threshold of its GLB is diffuse** (`alphaMode: MASK`): round holes cut cleanly, smooth decline of alpha gives a grain, not a step. The coating in the mips should be kept by yourself.
  - ** `rotation` matrix of the object layer** is used as "world = M · his": check box with strings (0,0,1), (1,0,0), (0,1,0) lay down a pole along the +Z world.
  - **The color of the tops of the engine does not read:** loader GLB only `POSITION`, `NORMAL` and `TEXCOORD_0` (by code, `COLOR_0` string is not in `Jivat/game` ). Darkening at the root - only in texture.

  | Front | Behind |
  |---|---|
  | ![front](shots/own-glb-front.jpg) | ![rearward](shots/own-glb-back.jpg) |

## 5. Why did our layer come out flat

1. **There's no shadow between blades of grass.**  `sparse_grass` scan is shot so that there are no shadows in color: they should be given light in the game. He can't give them on the plane. Original paints slits in texture.
2. **Average, not scatter, fits in.** The color of the layer is reduced to the average painted grass; there are fewer dark and light pixels than in the original.
3. **One shade on the whole edge.** No spots drier and darker.
4. **Short grass in the scan.** Taken from above, there are no long leaves - the torn edge turns out to be small, from a distance it is straight.
5. **No silhouette.** Hanging beams -- geometry.

## 6. A way for us

Three steps, each suing by personnel separately.

1. **layer.** Burn grass in Blender from a model, rather than taking a flat scan: a top view of the `grass_medium_01` (CC0, already downloaded) gives a color with a shadow between blades of grass, height and normals with long leaves. Color and scatter lead to the original's painted grass on screen: Medium and contrast. Add a large hue noise and dry spots.
   - **State (2026-11-13):** three circles made, in the third the leaves are matte and the color is reduced to the original in the fences — [came out](../../content/2026-11-landscape-pilot/b3-rock-material.md#grass-layer-material-with-depth), [what else is wrong](../../content/2026-11-landscape-pilot/b3-rock-material.md#what-else-is-wrong). Lesson for the following steps: the roughness of the grass scan (on average 0,70, in grass blades from 0,44) in our render gives white glare. The grass should be matte (0,9 and above), otherwise it turns pale in the sun, and the color is not reduced to the original by one multiplier.
2. **Beams on the edge, test without engine edits.** Three to five variants of the beam on 20–36 triangles from the same grass grass, leaves 20–50 cm, part hangs. The dimming at the root is in the texture, the normal vertices are deployed up and out in the model itself. Place on the upper edge of the `STEIN_02/04` bands in pilot views a layer of objects. First, check the two "not checked" sections 4.
   - **State (2026-11-14):** both questions are closed by the staff (section 4). The test was completed in two circles: five shapes in two sizes 24–48 triangles with both sides, one atlas 2048², placement layer-limit same arithmetic as in the shader. The first circle gave dark wedges instead of leaves: the cards were bundles whole, wider than the strokes of the original. In the second card, the cards are collected from individual grasses with a width of 1,5–3 cm, and the bundles are read by hanging leaves. The veil is heaped with intervals up to 4 m;  [reception](#7-acceptance) is not a flaw. Open: in the sun bundles are greener than the yellowed layer. Price in `road-3` frame - within noise. Detailed — [edge-bundles](../../content/2026-11-landscape-pilot/b3-rock-material.md#bundles-on-the-edge).  3 Lessons: Leaf width is more important than number of triangles; one noise mask should not decide whether "there is a beam,"and "what it is".
3. **Grass system** (step5): blades of grass in the ring at the camera, the color of the base from the ground, wind in the tops with vectors of motion, lumen for the sun, shadows only receive. Designed by a separate note after the stage 2.
   - **State (2026-11-14):** made wind and lumen - [live-folio](../2026-11-14-living-foliage/README.md#outcome): field `foliage` recording material, the weight of the beam geometry without a new attribute, the vectors of motion from the past tick, the same wind in the shadows, the lumen through the 6 bit prompts G buffer. The sheet leans at the wind and swings its pendulum: with 14 m, the edge moves all the time, the lumen is warm yellow-green. Price before the rule change was in the noise and on the view with bundles at the camera; I didn't get it after. Reservations: in a gust, the leaf swings widely on the slope, and along the edge only ripples of waves run. The shadows are cast – "shadows only receive" remains the system of instances.
   - **State (2026-11-14, later):** ring by camera, instances, levels and shade from the ground are made on the pilot's meadow - [grass-plant](../2026-11-14-grass-system/README.md#outcome): field `grass` textures of the earth, blades of grass geometry by 16 bytes in the buffer arrangement on the fly in integers, ring 64 m with decreasing rank, root color from the ground, gust of a running front (reservation about ripples along the edge is removed: pressure is taken in place). The grass doesn't cast shadows. The thickest view is worth a frame of the +0,5–0,8 ms video card in 2560×1440. Open: the direct border of grass with the road on one form - waiting for the mixing of earth materials; Metal untested.

## 7. Acceptance

User, 2026-11-13, by frames of the 1 stage: you do not need to repeat the original in small details; we carry the spirit, concept and scale, make it lively and modern ([rule](../../../docs/remaster-pipeline.md)).

- **Who and what:** user by frames "original | new" ledge and wall by the road, in the afternoon and in 17:30, and by clip of the passage. Grass movement and flicker are judged only by clip.
- **Acceptance question** — is the plan of the place (overgrown edge of the rock, wild grass hanging on the stone) and its range preserved, and has it become more alive. The coincidence of strokes, length of tongues and brightness in pixels with the original is not required.
- **The original sets the color family,** not a number: the measurement of brightness against the original remains a rough test "does not glow or black", you do not need to adjust it further.
- **Number-fence:** cost of G buffer and frame pass.

## 8. What's not found

-  Ghost of Tsushima (GDC 2021) Grass Report: Slides Closed, No Transcription. Numbers "15 and 7 vertices per blade of grass", "83 thousand blades of grass per 2,5 ms" go without a source.
-  Horizon slides on grass light read only in geometry; formulae of light - by retelling.
- Grass density and range in the games, except mods Skyrim.
- Measurement of lumen, grass shadows and shell layers on RTX 3080 and M1 Pro.
- View and size of the edge of the turf on the cliff; play-dress.
- Measured color of live and dry grass in visible range.
