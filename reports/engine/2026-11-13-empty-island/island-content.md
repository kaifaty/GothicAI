# Island content (8.5 step): a note before work

Step 8.5 ["empty-island"](README.md).  2026-11-13 user chose the generator in the code ("Yes, come on, generator"): in git there is no binary content file, the generator works during assembly and writes to the build folder. Study — 2026-11-13, `main` `e3e5d9ec2`.

## Goal

Island – Test content of the program on one platform (8.6) and its run on the same platform Ryzen (8.7). It must use everything that the program will check:
- loading of pieces of land across their borders;
- map-paper `materials.json`;
- sky, sun, water;
- static glTF.

It's not a remaster's asset, and beauty is not the goal. But the island doesn't have to look broken. From above read three zones: beach, meadow, stone. The stream runs from the hill to the sea. Not visible:
- stitches;
- stretched;
- repeat-net;
- serrated material-bound.

## What it looks like in practice: a standard with numbers

| What | Number | Source |
|---|---|---|
| Field | 6×6  64 m = 384×384 m pieces. Land about 280–300 m across, at the edges of the field is not less than 40 m of the sea: the shore does not touch the border. | plan 8.5 |
| Beach | Width 15–30 m. Slope at water 1:15–1:50 (1–4°): in fine sand slope of the flat, in large steeper. In the Canaries, the fine sand measured 3–7 %. The back of the beach rises 1,5–2,5 m above the sea to the meadow. | [Woodruff et al. 2021](https://websites.umass.edu/woodruff/files/2021/09/45_Woodruff_etal_2021_MarineGeology.pdf), [ULPGC](https://accedacris.ulpgc.es/bitstream/10553/773/1/2114.pdf) |
| hill | Top at 25–35 m above sea. Grass slopes aren't steeper 25–30°. The stone emerges where the slope is steeper than about 35° (the angle of the natural slope of dry sand ≈ 34°), and on top of the rock. From the beach to the top there is a path that the capsule can walk. | geomorphology |
| Stream | Flows from the spring on the hillside to the sea. Width 1,5–3 m, depth 0,3–0,6 m. Sloping 3–8 % on a steep area, at the mouth. The wavelength of the bend is approximately 10–14 width of the (bed Leopold and Wollmann rule). Downstream, the bottom just goes down. | Leopold & Wolman, 1960 |
| Albedo, linear |  0,35–0,45 dry sand, wet 0,2–0,25. Short grass 0,2–0,25, tall 0,16–0,18. Stone 0,2–0,35. The texture is no more than ±10 % bright, otherwise it reads like noise from the top. | [table Corona](https://forum.corona-renderer.com/index.php/topic,2359.msg17366.html), [Unity](https://docs.unity3d.com/kr/2018.3/Manual/BestPracticeMakingBelievableVisuals5.html) |
| Roughness |  0,9–1 dry sand, wet 0,4–0,6. grass 0,8–0,95. Stone 0,6–0,85. | same |

Albedo tables are collected second-hand and differ in several units sRGB. These are frameworks, not precise goals. Translating to sRGB requires an accurate curve, not a degree 2,2.

## How others decide and where the traps are

- **Island shape** — noise minus slump to the edge. He does Red Blob Games: [physique](https://www.redblobgames.com/maps/terrain-from-noise/islands.html), [relief](https://www.redblobgames.com/maps/terrain-from-noise/).
  - Trap: round symmetrical volcano, "if"the altitude depends only on the distance to the shore ([polygon map generation](https://www.redblobgames.com/maps/polygon-map-generation/)).
  - Treated by low frequency noise over distance and shifting the hill from the center.
  - Recession functions have their own choice: Square Bump gives a solid shape, Smooth retains more indentation.
- **Stream.** The channel cuts along the curve, which only descends: the height of the bottom is the minimum of the relief and profile of the curve.
  - Trap: a channel that goes uphill or rests on a bump.
  - Trap: the bed is already the stride of the grid, then the shores are obtained by a ladder. Next to the bed, the grid is smaller, or the bed is cut along its strip of triangles.
- **Materials boundary.** The earth engine draws one material per triangle, there is no mixing on the mask, as in Gothic.
  - Trap: classification by triangles of the correct grid gives a jagged ladder.
  - Output: Cut triangles along the classification field level line (marching triangles). Then the boundary is a smooth curve, like a coastline.
  - Transitional strip (for example, sand with grass) - if desired.
- **Repeats.** The 4 m tiles are repeated on the island about 90 times in each direction, and a grid is visible from above. The engine for this has `antitile` (`offset`/`rotate`, `antitile_cell`) in the `materials.json`. Inigo Quilez sort out: [texture repetition](https://iquilezles.org/articles/texturerepetition/).
- **Procedural textures.**
  - Noise loops around the grille, otherwise a seam is visible at the junction of the tiles.
  - Normal is considered from height filter Sobel.
  - Trap: "procedural" view - one frequency, even contrast. You need several octaves and a large pattern: pebbles and shells in the sand, spots on the grass, cracks on the stone.
- **determinism.** Noise – on an integer grain hash, without `rand()` and without depending on the order of the flows. Then two runs give the same bytes, and the assembly does not reassemble the excess.

## What Engines and Tools Can Do

Code parsing — 2026-11-13. All files below - the `platform` layer `LAYER_RULES`.

- **Earth.**
  - `writeWorldChunks(asset::WorldMesh, WorldChunkSource, dir, 6400)` (`common/worldchunks.h`) cuts one common posh into pieces of 64 m and writes `world.json` and `chunks/<x>_<z>.glb`. The seams between the pieces are common in construction: the generator builds one mesh, not 36.
  - `readWorldChunks(dir, override, ChunkTable*)` (`common/worldchunksruntime.h`) read back.
  - Format - centimeters, X axis reflected, Y up ([format](../../../docs/asset-migration.md#peace)). Trap - the order of circumvention of triangles when reflecting X.
- **Materials of the world.**
  - `asset::Material` (`common/asset/material.h`): name, group (`MaterialGroup::WATER` - water), `texture` type `ИМЯ.TGA`.
  - Texture is what you look for:
    - PNG or DDS by name in `JIVAT_TEXTURES` (`Resources::indexHdTextures`);
    -  `albedo`, `normal`, `orm` cards `<JIVAT_CONTENT>/materials/materials.json` (`Resources::indexMaterialMaps`). This is **only DDS** and the Tempest codec reads **only DXT1/3/5** (`pixmapcodecdds.cpp`).
  - `squish` lie `lib/Tempest/Engine/thirdparty`. A sample of DDS writer with mips — `scripts/hd/texpack.cpp`. `stb_image_write.h` — for PNG.
- **Objects.**
  - `<JIVAT_CONTENT>/meshes/meshes.json`: `{"ИМЯ": {"glb": "путь.glb"}}` (`Resources::indexMeshOverrides`).
  - GLB skinless `loadGltfMesh` (`common/gltfmesh.h`); texture has the same search rule for the name of the material.
  - There are two common GLB assistants: `common/gothicglb.h` (`writeFile`, `materialJson`, `parseGlb`) and the piece writer himself. There is no separate writer of static GLB.
- **Sky** (`common/graphics/sky/sky.cpp`).
  - Two cloud layers day and night: `SKYDAY_LAYER{0,1}_A0.TGA` and `SKYNIGHT_LAYER{0,1}_A0.TGA`. There are options for world: `SKYDAY_<МИР>_LAYER0_A0.TGA`.
  - The sun and moon take their name from `Settings::getS("SKY_OUTDOOR","zSunName"/"zMoonName")`. In the back of the settings is the name she will return.
  - No textures, instead of black.
- **Footage without window.** `tests/platform_draw_test.cpp` draws `Renderer::draw` in a picture without `Gothic` and without a base, with stubs `tests/platform_services.h`. Time of day is taken from `worldTime()` plug. This is the model used to capture the island's footage.
- **Build.** `JIVAT_SOURCES` is collected by the `common/*` template, so the folder outside of `common/` does not enter the engine library.

**Gaps – Check at the beginning of the work:**
- sky without cloud textures: all sky is black or only cloud layers, and which channel or alpha layer reads the shader;
- does water (`MaterialGroup::WATER`) appear in a frame without `Gothic` and what is missing;
- does the color of the top (`VertexFeature::light`) affect the lighting of the ground. If so, it is a way to make a large color difference without mixing materials;
- limit of the capsule slope (`createVirtualCharacter`, `maxSlope`) - the path to the top is checked with it.

## Approach

- **Generator** —  `island-content` in `Jivat/island/content/`, the `island` layer, it is only allowed on the platform. The purpose of the assembly starts it and writes in `<сборка>/island/`:
  - `world/` — `world.json` and pieces;
  - `content/materials/` — `materials.json` and DDS;
  - `content/meshes/` — `meshes.json` and GLB;
  - `textures/` — sky-light sunshine.
- **relief.**
  - Map of elevation on the entire field 384×384 m: noise minus distorted decline to the edge.
  - The hill is shifted from the center, with the exit of the stone.
  - The stream is a curve from the spring to the sea, cut into the relief.
  - The seabed reaches −5…−10 m at the edges of the field.
  - The grid step is chosen from the size of the stream and beach; nothing more 400 thousands of triangles.
- **Materials:**
  - sand dry and wet strip (by the water);
  - grass;
  - stone;
  - stream-bed;
  - sea-water.
  
  Boundaries are cut down by level lines. Each material has albedo, normal and ORM in DXT with mips and `antitile`.
- **Objects.** 3–4 stone forms (distorted sphere, flattened and half in the ground) and a canopy of pillars, beams and boards. Where they stand, decides 8.6.
- **Sky.** Clustered clouds for two layers day and night, the disk of the sun and the moon.

## Acceptance

- **Build.** The generator is launched by the assembly target and writes only to the assembly folder. Two runs give the same bytes. The run time is in PR.  git does not have binary content files.
- **Contract** — test without `Gothic` and without base:
  - `readWorldChunks` reads;
  - triangles, materials and boundaries are the same as what is written;
  - beachside 1–4°;
  - frame-height;
  - stream-bed does not rise downstream;
  - the path from the beach to the top passes under the limit of the inclination of the capsule;
  - the textures of the sky and materials are named after themselves.
- **Eyes on me.** Photos via `Renderer::draw` in midday sun:
  - island-up;
  - near the top above the junction of four pieces and the border of the beach with the grass;
  - slant-side view of the beach on the hill and stream.
  
  The frames are taken by the user. If the second round of edits of the type is not accepted, the third selection does not (begin rule `AGENTS.md`).
