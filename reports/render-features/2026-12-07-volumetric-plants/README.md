# Research and Plan: Volumetric 3D Plants and 3D V Cross-section of Grass Grass (`GrassField`)

Date: 2026-12-07
Branch: `feat/grass-volumetric-plants`

---

## 1. What it looks like now - auditing flat elements

By 4K frames (`meadow_macro_close.png`, `meadow_topdown.png`, `east_forest_low.png`) and code `Jivat/common/graphics/grass/`:

1. **Meadow flowers and grasses (`KindFlower`, 8 species):** in the near belt (`0–14 м`) is drawn as **3 cross-card** (`Flora3DNearLink = 5`, 18 vertices / 12 triangles) with 2D atlas. On top (`meadow_topdown.png`) and at the angle of 30–60°, a flat "postcard star" (`*`) is read, the flowers do not have horizontal 3D cups looking up to the sky, and spread out 3D socket leaves. In addition, without a local `.dds` atlas, they roll back to a single flat SDF card.
2. **Forest ferns (`KindFern`) and marsh horn (`KindCattail`):** are drawn **flat-card** (`grassFernCard`, `grassCattailCard`) with `discard`. In `east_forest_low.png` in the foreground on the left, a flat fern card immediately gives cardboardity.
3. **Near grass (`GRASS_PLAIN`):** even in 14 segments, **flat-ribboned 2 vertex** remains in length – the side is collapsed into a sheet of paper, without a physical V trough.

---

## 2. How to solve in AAA and what traps

- **Hybrid 3D meshes near + cards away** (*Horizon Forbidden West*, *UE5*, *KCD2*):
  - In the near belt (`0–12 м`) of flowers, ferns and horns all **`~300–800` frame-shot** (2–4% from grass).
  - Real 3D meshes (`140–216` triangles per bush) give:
    - honest 3D silhouette from any angle (including top view `90°` and macro `0.3 м`),
    - **0 `discard`** (solid 3D petals, stems, wai and leaves work with `early_fragment_tests` hardware, reducing pixel overdraw compared to alpha cards!).
  - **The trap of outsiders:** storing messes only in the local content cache breaks the autonomy of builds and CI when synchronizing content. The built-in procedural 3D library of botanical mixes (`Grass::buildFloraMeshLib()`, `< 180 КБ` VRAM, like `Grass::buildBladeAtlas()`) works deterministically on any machine without external dependencies.
- **3D V-grass-section (3 vertices in width)** (*Ghost of Tsushima*, AMD GPUOpen):
  - Left edge – deep central keel – right edge (`3*s + 1` vertices, `4*s - 2` triangles).
  - Gives a real 3D volume when viewed from the side and separate lighting of the left and right half-face when `0` `discard`.
  - When limited to macro-square (`lodDist < 60 см` → `0–2.6 м`, ~900 adds) all the notes ~`+50k` triangle (`+2.8%`).

---

## 3. Architecture in Jivat

### Part C – Physical 3D V cross section of near grass grass (`JIVAT_GRASS_VBLADE=0`)
-  `grasspack.h` adds `appendVStrip(first, segs)` (`3*s + 1` vertices, `4*s - 2` triangles).
- `Clump3MacroLink = 12` (`< 60 см` square → `0–2.6 м` meadows) `3 × 12`-segm 3D V grasses (`111` vertices, `138` triug.).
- `Clump2MacroLink = 13` (`< 60 см` square → `0–2.6 м` forest) `2 × 12`-segm 3D V grasses (`74` vertices, `92` triug.).
-  `grass.vert`: Central vein (`side == 0`) recessed along `-faceN` on `0.30 * across * sin(t * pi) * (1 - 0.30 * t)` (smoothly goes to zero at the root and tip) left/right edges receive a separate faceted normal, projective UV trapezoids are stored on both sides, `offPrev` takes into account the V shift for accurate motion vectors.

### Parts A + B — 10-specific library of true 3D plants (`JIVAT_GRASS_FLORA_MESH=0`)
- New module `Jivat/common/graphics/grass/grassfloramesh.{h,cpp}` generates upon initialization `GrassField` static GPU SSBO (`~160 КБ` VRAM) with **10 botanical 3D Messages** (up to `216` triangles / `648` vertices in appearance, **0 `discard`**):
  0. **Chamomile (`Oxeye Daisy`)**: 3 curved 3D stem, rosette root leaves, 3 inclined 3D cups on 10 volume petals + convex golden core.
  1. **buttercup (`Buttercup`)**: branching 3D stems, fingered root 3D leaves, 3–4 deep glossy 3D bowls over 5 concave petals + stamens.
  2. **Red clover (`Red Clover`)**: 5 sprawled 3D shamrocks with pale V mark + 2–3 voluminous spherical oval pink-purple 3D heads with sepals.
  3. **Vasilek (`Cornflower`)**: 3D-stems with narrow leaves + 3 bulk basket bowls with green scaly wrapping and funnel of blue 3D petals.
  4. **Field poppy (`Red Poppy`)**: 3D-stems + 2–3 large concave ruby 3D bowls from 4 wide overlapping silky petals with dark center and seed box.
  5. **Plantain and clover (`Broadleaf Rosette`)**: low lush 3D socket made of 7 wide spoon-shaped V-folded leaves + 3D-shafts + green spikelets.
  6. **Millennium-leaf (`Yarrow Umbel`)**: 3D-stems, cirrus root leaves + convex 3D umbrella of 9–11 bulk cream-white inflorescence-shields.
  7. **A broomstick of wild cereal (`Wild Grass Panicle`)**: 2–3 high curved 3D stem with a snorting bulk crown of 14–16 3D spikelets.
  8. **Forest and marsh fern (`KindFern`, `3D Fern Bush`)**: a 3D-volume funnel of 6 curved 3D-wai (internal young + external spread), each with a V-fold and pairs of volumetric share-feathers.
  9. **Swamp horn (`KindCattail`, `3D Cattail Clump`)**: 3D-stem, volume 6-faceted velvet brown 3D-cob with apex spike + 4 long sleeve 3D-sheet with V-section.
- New mode in `packIndices`: `FloraMeshLink = 14` (`216` triangles = `648` consecutive indices per plant; `64 × 648 = 41 472 ≤ 65 535` — compatible with all `PackSizes`, `drawIndexedIndirect` and `GRASS_GPU_CULL`).
- New shaders `Jivat/shader/grass/grass_mesh.{vert,frag}` (`layout(early_fragment_tests) in;`, `0` `discard`):
  -  `blade[bladeIndex]` + `span[]`/`compact[]` (zero flow CPU, `placementKept` does not change).
  - Bind the 3D bush to the normal slope `gn`, turn on `facing`, bending in the wind `bladeTilt` and from the feet of the hero `GrassBend` proportional to `windFlex`, scale smoothly before moving to long-range cards (`10.5–12 м` for flowers, `14–16 м` for ferns / rogoz).
  - Harmonize green stems/leaves with the tone of the local land (`harmonyWeight`), while maintaining the pure natural environment petals and inflorescences, with full PBR (ORM, SSS light, specular AA, `EnvField` fire/fluor, accurate motion vectors).

---

## 4. Acceptance criteria and results (`volumetric_v1` → `v2`)

- **Iteration `v1` → `v2`:** after visual review `v1` improved:
  - `buildGrassPanicle` (7): untied grains replaced by 14 graceful, stem-attached 3D spikelets;
  - `buildFern3D` (8): 5 graceful wai with 9 pairs of narrow feathers (`pW = 0.022`) in deep forest olive tone (`harmony = 0.96`);
  - `wideCup` (buttercup,)poppy: rounded 6 top cups of petals + delicate buttercup size + seamless procedural micro-infection and veins in `grass_mesh.frag`;
  - radii of 3D mesh compressed to `9 м` (flowers) / `11 м` (ferns) / `14 м` (hornose).
- **Numbers and checks (`v2`):**
  - `gothic-grass-test`: **23 197 880** checks (`floraMeshLib`, `packIndices` 1.14, `placementKept`, circuit breaker defaults) – passed; `engine-platform-link`, `engine-rpg-link`, `engine_layers.py check`, `debt.py check`, `check.py run --all` (`test_engine_link_census.py`, 6/6) — green.
  - `meadow_dense`: `2 181 375` triangles (`206` draw calls —  +1 draw relative to `v5`, **`0 Б` supplement. RAM grass-buffer**, `< 200 КБ`, total SSBO 10 species, **`0 мс` CPU**, `0` `discard`).
  - `east_forest_low`: `1 633 755` triangles (`317` draw calls without growth draw calls).
  - On 4K `meadow_topdown`, `meadow_macro_close`, `meadow_dense`, `meadow_eve_backlit`, `east_forest_low` and `lobart_road` plants look full-bodied from any angle (including top view and 2 x macro-crop 3D V grasshoppers).

---

## 5. Iteration of `pbr_v1` → `pbr_v2`: 10 species from TRELLIS.2 (`1024_cascade`) + 3 level PBR LOD

By user decision, procedural low-poly flowers are left as an autonomous backup path (fallback for assemblies without external content and CI), a for the main visual collected 10-species photorealistic 2-LOD 4K PBR pack on `dev-ubuntu` (RTX 3090) via **TRELLIS.2-4B** (`1024_cascade`, O-Voxels, MIT).

### Local 3D+PBR generators (RTX 3090 24 GB)
- **TRELLIS.2-4B (MIT, O-Voxels):** best local choice for thin open botany (petals, stems, wai fern) with native PBR (`albedo`, `roughness`, `metallic`), ~4–8.7 GB VRAM.
- **Pixal3D (TRELLIS.2 + DINOv3):** tested on chamomile in the pilot - petals are thinner / noisier with simplification + axis blockage under the angle of the reference camera.
- **Hunyuan3D 2.1 / TripoSG / UltraShape 1.0:** SDF-generators are focused on closed solids (glue the gaps between the petals / leaves) or do not give native PBR.

### Simplification and baked goods pipeline (`scripts/content/grass/build_flora_mesh_pack.py`)
1. **Trap SDF-resh and parallel GPU QEM (solved two-step):**
   - `cumesh_clean.py` (`remesh_narrow_band_dc`) dissolve paper-fine.
   - Direct `CuMesh.simplify(5400)` in one step `5M → 5.4k` collapses smooth cylinders (corneal cobs) and thin stems (thousand-leaf, broomstick).
   - **Working two-step recipe:** GPU `CuMesh.simplify(40000)` + `remove_duplicate_faces()` + `repair_non_manifold_edges()` →  Garland-Heckbert QEM (`Blender Decimate COLLAPSE`, `0.18 с`/mix) in `LOD0` (`5 400` tris) and `LOD1` (`2 200` tris). The cobs of the horn and all the stems remain 100% intact.
2. **GPU-scatter-and-busher `nvdiffrast` (100% MIT CuMesh):**
   - `CuMesh.uv_unwrap()` (Xatlas) without `unify_face_orientations()` (so as not to twist open bifacial inflorescences).
   - `cuBVH.unsigned_distance(P, return_uvw=True)` — the exact nearest triangle on a raw 5M mesh (`0%` black misses on thin petals).
   - Dual-hemispheric 16 `cuBVH.ray_trace` AO (excludes dark dots inside cups) + derivative channels of botanical `SSS` and green harmonisation masks (`harmony`).
   -  4K power-of-two Atlas (`4096×4096`):  `0..9` (`1024×1024` for `LOD0`) +  `10..12` cells by 2×2 (`512×512` for `LOD1`), dilatation of `16 px` per tile, DXT1 (`albedo.dds`, `normal.dds`) and 4 channel DXT5 (`orm.dds`) via `character_tool.body.dds.write_dds`.
3. **Pack format and engine integration (`materials/grass_flora_mesh/`):**
   - `meshes.bin` ( `"GFLM"` v1, `10.74 MiB`, `161 662` vertices, `LOD0 = 5 400` tris, `LOD1 = 2 246` tris) + 4K `albedo.dds` (11 MB), `normal.dds` (11 MB), `orm.dds` (21 MB).
   - Dedicated 32-bit `Tempest::IndexBuffer<uint32_t>` (`floraMeshIbo`, `Grass::floraMeshIboIndices`) removes the `uint16_t` restriction for highly polygon `LOD0`/`LOD1` for any `JIVAT_GRASS_PACK=1|4|16|64`, `INDIRECT`, and `GPU_CULL`.
   - Progressive 3-level LOD over distance 2 m square (`grassdraw.cpp`):
     - `LOD0` (`FloraMeshLod0Link = 14`, `~5.4k` tris + `1K` PBR): `0–3.2 м` (flowers,) `0–4.2 м` (ferns), `0–5.0 м` (hornoses);
     - `LOD1` (`FloraMeshLod1Link = 15`, `~2.2k` tris + `512` PBR): `3.2–9.5 м` (flowers,) `4.2–12 м` (ferns), `5.0–15 м` (hornoses);
     - `LOD2` (`Flora3DNearLink`/`Flora3DFarLink`/cards:)further to `35 м`.
   - `grass_mesh.frag` (bindings `11–13`, `early_fragment_tests`, `0 discard`): `sRGB→Linear`, the tangent normal of TBN with double-sided reflection delicate harmonization of only green leaves with the tone of the local land (`texO.a`) while preserving the natural colors of the petals.

### Checks `volumetric_pbr_v2` → `v3`
- ** `v3` revision for visual review `east_forest_low.png`:**
  - For the two most openwork species (`7: panicle` and `8: fern`), where the single-angle TRELLIS.2 either flattened oatmeal spikelets into ripped diamonds or glued ~300 fern feathers into a solid sheet, added a [`scripts/content/grass/build_lacy_species.py`](../../../scripts/content/grass/build_lacy_species.py) (`--override-dir` in the silk `build_flora_mesh_pack.py`):
    - **`fern` (look 8):** a real 3D funnel from 8 wai (`LOD0 = 5 401` tris, `LOD1 = 1 774` tris, `0 discard`) — 3D rachis + ~320 of separate V folded 3D feathers with real air between each feather + 3 curled brown sprouts in the center.
    - **`panicle` (look 7):** 100% solid volume 3D-ears on strong 3D stems (`LOD0 = 2 798` tris, `LOD1 = 1 124` tris, 24 V-grass socket + 5 ears with bulk grain scales, zero hanging fragments).
  - Increased volume in the shadow (`grass_mesh.{vert,frag}` + `build_flora_mesh_pack.py`):  per-vertex deep AO (`outVertAo`, `matInfo.z`), squirted AO (`0.16..1.0` instead `0.38..1.0`), tangent normal increased (`texN.xy × 1.25–1.32`) and the normal upward block removed (`+0.04 Y` instead `+0.14 Y`).
- `gothic-grass-test`: **23 142 815** ( `floraMeshIboIndices` and round-trip tests `loadFloraMeshPack`), `engine_layers.py check`, `debt.py check`, `check.py run --all` (`6/6`) – all green.
- 4K- `volumetric_pbr_v3` (Mac, 6, `60 с`): confirmed download of `pack_v3` (`138 840` vertices, `LOD0 = 5 401` tris, `LOD1 = 2 246` tris). On `east_forest_low` and `meadow_eve_backlit`, flat fragments and "solid leaves" of the fern completely disappeared: every spikelet and every feather of the fern have an honest 3D volume and deep shading.

###  `v4` → `v5`: Megascans-level photoscans for `fern` and `panicle` + the back of the sheet
- **Reason for the refinement:**  `v3` visual review corrects `fern` and `panicle` geometry, but procedural `sin()` textures were too clean, acid-green and "plastic" view compared to the original Gothic forest fern (`NW_NATURE_FERN_01`, muted earth-olive tone with dark veins and 3× microcontrast).
- **Phototextures in [`scripts/content/grass/build_lacy_species.py`](../../../scripts/content/grass/build_lacy_species.py) (`--scans-dir`):**
  - Instead of the procedural casting, the 4 of individual actually photographed strips of fern feathers are extracted (`fern_scan.jpg`, the isolation of the largest bonding component + line-line rectification without gray background, with dark central veins, serrated lobes and brown spores) + fibrous brown ruschis + chestnut sprouts.
  - For `panicle` (`glume_scan.jpg`) cut 2 strips of ribbed olive leaves, 1 stripes of dry straw stem and 4 stripes of golden straw and olive spikelet scales with natural spotting; scalp-shaped (`LOD0 = 2 854` tris).
  - Multi-scale Sobel normal mapmicro-AO veins and micro-roughness are calculated directly from the photoscans (`_photo_to_pbr`).
- **Calibration of PBR albedo and lumen (`v4` → `v5`):**
  - In `v4`, dark photoscan + low `ao_floor = 0.42` + hard vertex AO made `fern` too dark in the forest shadow under the spruces; in `v5` albedo calibrated for physical unshadowed PBR diffuse (`~0.48 sRGB`, preserving dark veins and without leaving for acid green, `harmony = 0.34`, `ao_floor = 0.62`, vertex AO `0.50..1.0`).
  -  [`Jivat/shader/grass/grass_mesh.frag`](../../../Jivat/shader/grass/grass_mesh.frag) adds soft transmission of celestial light through thin, translucent leaves when viewed from below (`backFace && through > 0.25`), removing the black dip on the underside of the drooping wai fern.
- **Verification `volumetric_pbr_v5_dds`:** `pack_v5` (`meshes.bin` `9.35 MiB`, `138 877` tops, `LOD0 = 5 401` tris, `LOD1 = 2 246` tris + 4K DXT1/DXT5 `albedo.dds`, `normal.dds`, `orm.dds`) - on `east_forest_low` and `meadow_eve_backlit` new 3D- fern gets in earth-olive range of the original Gothic fern, surpassing it in 3D volume, veins and details; wild `panicle` cereals look natural in the forest and in the evening meadow.
