# Bilateral materials: what is built

Date: 2026-11-17.  2 [tree-engine](engine-plan.md): The foliage card of its GLB is drawn, casts shadow and is visible to the rays on both sides, and is written once in the file. Before that, each triangle of the card was written twice with a reverse bypass: A has a 20 337 extra triangles from the 47 096.

## Where does the flag come from

** `"two_sided"` field recording `materials.json`**, not `doubleSided` from glTF.

| Value | What it does |
|---|---|
| `"same"` | both sides; side against bypass is illuminated by the same normal of the top. So lit the double card: the pair have one peak and one normal |
| `"flip"` | both sides; on the side against the bypass, the normal top is turned to the eye. This would light up a couple whose second copy has its normal |
| `"off"` or no field | material is one-sided, as before |

Not a string or any other word (`true`, `1`, `"Flip"`, `"both"`, `""`) – the record is rejected in its entirety, as if it were an error in the `antitile`.

Why not `doubleSided`:

1. **Base prints.** The glTF flag would read the `gltfmesh.cpp` bootloader, and it is included in the imprint of the database format (`cmake/BaseFormat.cmake`). The downloader would require a new base for everyone. Record parsing (`resources_textures.cpp`) is not included in the print: the format of the database and the print have not changed.
2. **Files ready.** `rigging_set.py` already writes `doubleSided: true` in its GLB, exporter Blender - any material that does not include cutting off the inverse edges. If the engine started reading it, the finished content would silently change the look and shadows.
3. **Place.** The properties of the render material already live in the record: `antitile`, `foliage`, `projection`. One record, one material in all the bags.

Content scripts write `doubleSided` in GLB as a reference for other people's programs (Blender will show both sides of the story). The engine doesn't read it.

**Why do two things matter.** The task requires you to reverse the normal of the reverse side - this is the `"flip"`. But the cards of spruce carry not the normal of its plane, but the normal of the shell of the crown, one on both copies: the needle from the rear is illuminated as from the face. With `"flip"`, the species of spruce would change, and the task would be to remove the twins without changing the appearance. Therefore, spruce writes `"same"`, and her frames coincided with the previous ones before the noise of (the run section "Ele"). `"flip"` — for cards with normal plane; on the test, he matched a couple whose second copy carries its normal values.

## What was built

- **Recording → material → basket.** `Resources::MaterialMapFiles`  `MaterialMaps` carries `twoSided`; `Material::twoSided` it is included in the comparison of materials, so one-way, `same` and `flip` fall into different baskets. The basket gives shaders the bits `BK_TWO_SIDED` and `BK_TWO_SIDED_FLIP`.
- **Passages.** `Shaders::materialPipeline` for such material assembles the pipeline without cutting off the faces - in the main passage, depth passage, shadow cascades, VSM pages and lamp shadows, with and without mesmerlets. Shaders are the same. The key to the pipeline cache received a sign of "two sides": the other materials have the same pipelines, the bilateral one has one extra per passage, common to `same` and the other two `flip`.
- **Mashlets in VSM.** There the edges are cut not by the pipeline, but by the mesh shader itself (`main.vert`, `gl_CullPrimitiveEXT`). For a `BK_TWO_SIDED` basket, it leaves both sides.
- **Normal on the flip side.** `main.frag`, `sideNormal()`: when `BK_TWO_SIDED_FLIP` on the side against the bypass, the normal vertex is taken with the reverse sign - both for the G buffer and as the basis of the normal map. The lumen of the foliage (`foliage`, `translucency`) is considered in the passage of the sun according to normal from the G buffer, so it goes on both sides without its own editing.
- **Rays.** A copy of such material in the scene of rays receives `RtInstanceFlags::CullDisable`; geometry description – "bits two" sides "and turn normal". The alpha-test cycle (`rt_common.glsl`, `rayQueryProceedAlphaTest`) no longer misses the inverse edges of such material.  GI (`probe_trace.comp`) samples do not consider getting in its back side bad and with `flip`, the normal turns to the beam; the same is true of the paths and the rays.
- **Cut-offs of clusters along the cone of normals** there was no engine: there was nothing to rule.

Only works on the mix of objects (types `Static` and `Movable`). The world's mesh, skins, morphs and particles are drawn as before, even if the recording of their texture carries a field.

### Files

| File | What's in it |
|---|---|
| `common/resources_textures.cpp`, `common/resources.h` | field analysis, transfer to the maps of material |
| `common/graphics/material.h`, `.cpp` | `Material::TwoSided`, field |
| `common/graphics/drawbuckets.h`, `.cpp`, `shader/scene.glsl` | basket-beat |
| `common/graphics/shaders.h`, `.cpp` | pipeline without cutting, cache key |
| `shader/materials/main.vert` |  VSM page shadower leaves both sides |
| `shader/materials/main.frag` | `sideNormal()` |
| `common/graphics/rtscene.h`, `.cpp` | copy flag, bit description |
| `shader/lighting/rt/rt_common.glsl`, `rt/probe_trace.comp`, `pt/pathtrace_common.glsl`, `rt_dbg/rt_dbg.frag` | back-side |
| `tests/foliage_tree_test.h` |  `twoSidedRecords` test `gothic-material-texture-test` |
| `scripts/content/glb_cards.py` | `Mesh(pairs=False)`: card once, material is bilateral; `pairs=True` — pair |
| `scripts/content/mesh3d/blender/fir_tree.py`, `fir.py`, `tree_glb.py`, `tree_check.py`, `test_fir_tree.py` | spruce without twins, flag `--pairs`, checks |
| `scripts/content/fir_set.py` | foot-recording `"two_sided": "same"`; `probe … [--pairs \| --sides flip]` |
| `scripts/content/own_glb_probe.py`, `scripts/bench/own-glb-probe.bench` | second group of samples - the sides of the material |

The beams of meadow (`landscape_grass_tufts.py`) and the coarse spruce wind sample (`tree_wind_probe.py`) remained in the steam mode: their appearance and numbers this task does not affect.

### What happened differently than in the project

- **Flag is a field of record, not a field of record `doubleSided`**, two-value. Causes higher.
- **The side in the pixel shader.** Tempest he looks at the face clockwise, and the pipelines cut off the front lines. Therefore, the side that any material shows is the "reverse" for `gl_FrontFacing`, and the side is against the circumvention — `gl_FrontFacing == true`.
- **Pixel shader not reported `MESH_TYPE`.** The first test showed that `flip` does not change anything: the turn was under `#if (MESH_TYPE==T_OBJ)`, and pixel shaders are assembled without this definition. The condition is replaced by "non-particles"; the basket bit is placed only in the intersections of objects. It's the only editing round.
- **A one-sided card casts the shadow of the sun only by by bypassing the sun** — in all shadow paths, and on `main` too. Doubles were needed not only for the eye, but also for shadows. Bilateral material casts shadow on any roundabout.

## Sample of the sides

 `glb-probe-2` (`own_glb_probe.py`, outside git),  [`own-glb-probe.bench`](../../../scripts/bench/own-glb-probe.bench) booth on Ryzen, 2560 × 1440, noon. A series of 40 cm cards are tilted towards the sun and hang over a gray slab that takes shadows. The row is twice: bypassing the sun and bypassing it.

| Card | Purpose |
|---|---|
| `one` | one copy, one-sided material |
| `pair` | two copies with reverse bypass and general normals - former doubles |
| `same` | one copy, `"two_sided": "same"`, must match the `pair` |
| `proper` | two copies, the second normal of his side |
| `flip` | one copy, `"two_sided": "flip"`, must match the `proper` |
| `proper-leaf`, `flip-leaf` | the same with foliage: `foliage` without wind, `translucency` 0,6 |

![Sample of the sides](shots/two-sided-sides.jpg)

Frames when settings test bench by default (rays, VSM, mellets).  `p-leaf` and `f-leaf` are signature cards.

Number: median brightness (0–255) of half of a card with holes; in brackets - the median of its shadow on the plate. The stove in the sun — 161.

| Footage, roundabouts | `one` | `pair` | `same` | `proper` | `flip` | `proper-leaf` | `flip-leaf` |
|---|---|---|---|---|---|---|---|
| `sides-sun`, (sun-facing) | 136,4 (161 — no shadow) | 136,1 (75) | 136,0 (76) | 135,9 (77) | 135,9 (78) | 135,7 (76) | 134,9 (76) |
| `sides-sun`, from the sun (seeing the reverse) | plain (76) | 86,1 (74) | 85,9 (74) | 135,7 (75) | 135,8 (74) | 135,0 (85) | 134,7 (84) |
| `sides-lee`, the sun is in (the back of the sky) | not visible (161 - no shadow) | 134,9 (70) | 134,9 (70) | 84,7 (70) | 81,8 (70) | 83,1 (70) | 81,6 (70) |
| `sides-lee`, sunshine face (in the shade) | 85,6 (69) | 84,8 (70) | 83,9 (70) | 81,8 (70) | 79,9 (70) | 78,9 (81) | 76,9 (80) |
| `sides-through`, the sun is in (the back of the sky) | plain | 136,7 | 136,8 | 84,0 | 82,1 | 92,6 | 89,8 |
| `sides-through`, sunshine face (in the shade) | 83,9 | 82,8 | 83,7 | 83,1 | 81,9 | 92,2 | 88,6 |

- **`same` = `pair`** everywhere, difference 0,9.
- **`flip` = `proper`** light-up 0,3. In the shadow of `flip` below the neighbor on 2–3. It's a place in a row, not a material: in sets where `flip` and `proper`, `pair` and `same`, `proper-leaf` and `flip-leaf` switched places, numbers in places repeated to 0,1.
- **Shadow** gives any two-way card for both rounds (69–78 on the plate 161). A one-sided bypass to the sun does not give shadows and from the rear is not visible.
- **Light** (`sides-through`: the camera from the shadow side from the bottom looks to the)sun: the foliage is lighter than the same card without `foliage` on 8–9 and greener, `flip-leaf` - like `proper-leaf` in the same place.
- **No membranes** (`JIVAT_MS=0`): all numbers are equal to the default run before 0,1.
- **No rays** (`JIVAT_RT=0`, shadow VSM;  164): illuminated sides – 138,1 all; side of the shadow - 35,4 in `pair` and `same`, 30,6 in `proper`, `flip` and foliage; shadow of all pairs and two-sided cards - 81–87 (the foliage up to 93), in a one-sided bypass to the sun there is no shadow.
- **No rays or no rays VSM** (`JIVAT_RT=0 JIVAT_VSM=0`, cascades:)same cards, shadows — 85–94; same `JIVAT_MS=0`.

## el

 `fir-probe-3` set – the same places, grains, scales, turns and textures as the `fir-probe-2`, eating without doubles, recording paws with the `"two_sided": "same"`. One [`fir-probe.bench`](../../../scripts/bench/fir-probe.bench) run on Ryzen for each set, 2560 × 1440, noon, rays, VSM and thumps – as default in the test environment. The footage is shot on the same game tics.

| | `fir-probe-2`, pair | `fir-probe-3`, double-faced |
|---|---|---|
| The triangles of five oils | 232 532 | 132 106 |
| Eel A | 47 096 | 26 759:  6 422 bark, paws 20 337 |
| GLB eat A | 1,39 MB | 1,27 MB (tops are the same, shorter indexes) |

![Pairs of cards and bilateral material](shots/two-sided-pairs.jpg)

On the left are pairs of cards, on the right is bilateral material. Lines: `row`, `far`, `near`, `close`, `bough`.

**The view, shadow and tone have not changed.** Median brightness and average of a light tenth of the same areas left upper (and right lower corner in the pixels of the frame):

| The Domain | Median: Couples → Bilateral | Light 10 %: Pairs → Bilateral |
|---|---|---|
| `row`, crown (560, 120 – 1280, 960) | 21,4 → 21,4 | 87,1 → 87,1 |
| `row`, shadow (960, 1040 – 1600, 1140) | 48,9 → 48,9 | 130,3 → 130,3 |
| `far`, crown (1160, 400 – 1400, 1040) | 44,2 → 44,2 | 118,5 → 118,5 |
| `far`, shadow (560, 1110 – 1040, 1180) | 39,4 → 39,4 | 138,7 → 138,7 |
| `near`, crown (800, 0 – 1800, 1280) | 38,2 → 38,2 | 117,9 → 117,9 |
| `near`, shadow (760, 1180 – 1960, 1340) | 61,1 → 61,1 | 172,2 → 172,2 |
| `close`, crown (600, 0 – 2200, 1440) | 43,6 → 43,6 | 128,6 → 128,6 |
| `bough`, crown (1000, 380 – 2560, 1400) | 33,0 → 32,9 | 157,5 → 157,5 |
| `bough`, foot-land (700, 1100 – 1600, 1400) | 55,6 → 54,5 | 203,9 → 203,9 |

Integer frames, the average pixel difference is 0,02 level from 255 in four frames and 0,19 in four frames `bough`; pixels with a difference greater than 8 levels – up to 0,002 % and 0,52 %. Repeating `fir-probe-3` against itself gives 0,01–0,02 and 0,14; up to 0,0004 % and 0,29 %. So four frames matched up to the run noise.

Remainder - sunspot on the grass under the paw in the frame `bough`: the median below on 1,1, more 8 levels differ 3,2 % pixels of the area against 0,3 % in repetition. Individual blades of grass at the edge of the crown shadow are illuminated or not. The reason is no longer clear; look-alike.

**Frame time, rough:**  lockstep step between journal marks - 11,5–13,1 ms with pairs and 11,3–12,3 ms with double-sided material all 3 453 steps run – 44,4 and 42,9. One run at a time; it's a valuation, not a price measurement.

## Checks

- `gothic-material-texture-test` ( `twoSidedRecords`)test: field disassembled, five incorrect values reject entry; material with and without field - different baskets; the subject has its own pipeline for each of the four passes common to `same` and `flip`; at one-sided, at `"off"`, at a mixture of the world, skin and morph pipeline of the former.
- Shaders are going to `glslangValidator` when assembling the engine in all variants.
- `test_fir_tree.py`: spruce A - 26 500–27 000 drawn triangles, density, plane reversals and `COLOR_0` layout held; the pairing regime adds only doubles (47 096) and does not change either vertices or density.
- Footage of the sample and spruce - higher.

### Cards under the night lamp

`gothic-material-texture-test --two-sided` draws two cards with opposite bypass for each mode. It checks the coverage in the G buffer and in the shadow map and reads the bits of the sides from the basket sent to the shader. On a device with ray requests, the test also reads geometry descriptions from `RtScene`. With bindless support, it compares the receiver lighting before and after the shadow rays are turned on.

![Two rows of cards with opposite round under one lamp](shots/two-sided-lamp.png)

From left to right are `off`, `same` and `flip`. In the left column, only the bottom card is visible. The average lamp illuminates both. On the right, the top card turns the normal away from the lamp and looks dark. The cards of both bilateral materials cast shadows on a gray plane. The picture was taken without the sun and the light of the sky Mesa Lavapipe. Top and mesh shaders checked by one breakdown.

## Limitations

- Just mixing things up. Mesh of the world, skins, morphs and particles of the field do not read.
- The paths of hair, strands and eyes take normal without turning: `flip` does not work on them.
- The frame of the lamp above is filmed on a synthetic scene Vulkan. For the game scene, there are checks of the night lamp in NEWWORLD, Metal on Mac, the path tracer and the debugging view of the rays.
- In the sample of shadows takes the plate over the meadow, not the earth itself. Shadow on the ground - in the frames of the tree.
- Meadow bundles and coarse spruce wind sample still write doubles.
- The one-sided material behaves as before, including the shadow only when circumvented from the sun.
- The 20 337 triangles of fir trees are occupied on the same day: the hanging paws are assembled by [shoot-bundles](../../content/2026-11-trees/fir/README.md#grapes-of-paws), spruce A now weighs 45 167 triangles a the test holds 44 900–45 400 and 83 912 paired. The numbers of this note are spruce before clusters.

## How to reproduce

To save the frame without installing the game, pass the path to the test.  `gothic-material-texture-test --two-sided lamp.png` will indicate which shader the cards were drawn with and whether shadow rays were turned on.

```sh
U="uv run --no-project --with numpy --with scipy --with pillow python"
$U scripts/content/own_glb_probe.py glb-probe-2
JIVAT_CONTENT=$HOME/.local/share/gothic-ai/content-staging/glb-probe-2 TEMPEST_WINDOW_SIZE=2560x1440 \
  BENCH_HOST=ryzen scripts/bench.sh own-glb-probe /absolute/out
$U scripts/content/fir_set.py probe fir-probe-3 --textures $WORK/tex
JIVAT_CONTENT=$HOME/.local/share/gothic-ai/remaster/trees-fir/fir-probe-3 TEMPEST_WINDOW_SIZE=2560x1440 \
  BENCH_HOST=ryzen scripts/bench.sh fir-probe /absolute/out
```

`fir_set.py probe … --pairs` collects the former set with twins, `--sides flip` - spruce with a different field value. Without smacks, rays or VSM — `JIVAT_MS=0`, `JIVAT_RT=0`, `JIVAT_VSM=0` before `scripts/bench.sh`.
