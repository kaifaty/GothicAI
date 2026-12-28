# Near-Thumb Sod Carpet: Virtual Layers (Raymarched Parallax Shells)

Research and experimental plan, 2026-12-07. Continues [grass-system](../2026-11-14-grass-system/README.md) and [grassland](../2026-11-14-meadow-ground/README.md).

## 1. Goal

Make the near vegetable carpet under our 3D grass grasses (the `sward` sod layer, the radius of 0–10 m from the camera) really voluminous and fluffy, so that the ground in the gaps between the blades of grass and at the hero’s feet ceases to be read with a flat texture.

Limitations:
- **pitch** the accepted meadows are preserved, without a step on the boundary 6–10 m;
- **without `discard` and geometric overdrop** — one landfill, Early-Z is retained (grass is drawn before the ground), runs the same on Vulkan and Apple Metal;
- **flickerlessly TAA** and without changing the format of the base, print and size of `BucketGpu` (176 bytes);
- **manageability:** is turned on by `ground.carpet` field in `materials.json`, switched off by `JIVAT_GRASS_CARPET=0` variable for pure A/B comparison.

## 2. How the carpet is actually arranged - a standard with numbers

Under the standing stems of meadow grass lies a dense multi-tiered litter thick **5–7 cm**:
- **0–1 cm:** dark moist soil/humus, roots and pressed base of moss;
- **1–3 cm:** dense moss cushions, intertwined last year's dry and basal rosettes;
- **3–5 cm:** wide horizontal and inclined leaves of clover, small plantain, bent low blades of grass;
- **5–6,5 cm:** top leaves of clover, tops of mossy shoots and sticking straws.

Geometry of gaze in 3rd-person (gaming camera 1,6–2,2 m above the ground, resolution 2560×1440):
- At the distance **1,5–4 m** (under the feet of the hero), the angle to the ground is **25–75°** (`N·V` ≈ 0,42–0,96), 1 screen pixel ≈ 0,15–0,30 cm.
- With the thickness of the carpet **6 cm** parallax shift of the upper section relative to the soil reaches **2–10 cm (10–35 pixels)** - the volume is instantly read in motion and when you turn the camera.
- At gentle angles beyond **8–10 m** (`N·V < 0,25`), the earth is already 60–95 % closed by 3D grass grasslands ([2026-11-18-grass-volume](../2026-11-18-grass-volume/README.md)), so the virtual volume is not needed there and smoothly descends to a flat one `sward`.

## 3. How the industry decides and what traps

| Approach | Essence | Pluses | Pitfalls |
|---|---|---|---|
| **Geometric sheaths (Shell Fur, Lengyel 2001)** | Draw a mix of earth N times over with shift and `discard` | A real silhouette on the edges | Overdrop ×N, Apple Metal `discard` shuts down HSR, hard to dock with Gothic messes |
| **POM (heightfield)** | Beam on the `orm.b` altitude map in one pass | Very cheap, without new textures | Heightfield — solid-crust leaf-hole; grassy >5 cm gives "steps" |
| **Virtual layers (Raymarched Parallax Shells)** | 5–6 horizontal sections (slabs) 3D- Carpets are beamed **inside shader** front-to-back alpha | Real lumens and overhanging leaves (clover/moss over dark soil), without `discard`, Early-Z intact, Metal friendly and Vulkan | 1) Thin slice misses horizontal leaves → stove **plate-plate (slabs)**; 2)  2×2 atlas gives bleeding of mips at seams → use **individual textures in a bindless array** with hardware `REPEAT`; 3) Black border on alpha edges in DXT5 → mandatory **dilatation RGB** in transparent texels on each mipe; 4) "Floor" at sliding corners → `view.xz / (view.y + offset)` tilt limiter and smooth attenuation of depth to 6–10 m |

## 4. What our engine can do is code

- `Jivat/common/resources_textures.cpp`: `implLoadMaterialTexture(..., TextureKind::Color)` already accepts `TextureFormat::DXT5` (BC3 RGBA with full 8-bit alpha) and automatically puts textures under streaming control (`implTextureDemand`).
- `Jivat/common/graphics/drawbuckets.cpp`: layer `ground` lay down their threes `{albedo, normal, orm}` in bindlesssmack `fringeMaps` hardware-wise `REPEAT` and full mips -- no satin stitches.
- `Jivat/common/graphics/drawbuckets.h`  `Jivat/shader/scene.glsl`: at the end of `BucketGpu` there is a free field `uint32_t padding` (alignment to 144 bytes), and in `flags` there is a free bit `BK_CARPET = 0x4000000`. In 32, the `BucketGpu::carpet` bits are packed without changing the size of the structure: the shift of slices from `fringeTex` (3 bit) number of slices (3 bit, 2.6), carpet thickness in 0,25 mm (10 bit up to 25,5 cm) and tile size in cm (16 bit).
- `Jivat/shader/grass/grass_layers.glsl`: is called in the G landscape buffer (`main.frag`), it already has `pos`, `normal`, `dpdx`, `dpdy`, `scene.camPos`, `scene.sunDir`, and `fringeTexture`.
- Assets baking: `scripts/content/mesh3d/blender/meadow_patch.py` and `grass_patch.py` already bake seamless 3D torus meadows in Blender Cycles on Metal GPU,  `character_tool.body.dds.bc3` is already able to compress RGBA into DXT5.

## 5. Way to do it

### 5.1. Burning 6 slices in Blender (`meadow_carpet.py` + `landscape_meadow_carpet.py`)
Seamless torus 2×2 m (slice resolution 1024×1024 → **2 mm/texel**, the same density as the current `sward` 2048² on 4 m;  ~1,33 MB memory on DXT5 texture).
The composition of the 3D carpet is thick **6,0 cm**:
- soil `sparse_grass` + small stones near the ground (`0..0,8 см`);
- dense 3D-pillows of moss from small branching shoots and velvety buds (`0,3..2,8 см`);
- 3D-sockets of three-leaf clover (cup leaves with a light pattern on thin petals) and small broad-leaf sockets (`1,2..5,2 см`);
- tilt-up scans of `grass_medium_01` beams 15–55° (`0,5..5,8 см`);
- entwined (`0,4..4,8 см`).

**Six thick slabs (slabs):**
- `slice_0` (opaque floor:) `z < 1,0 см` (soil, roots, moss base);
- `slice_1..slice_5` (RGBA transparently): `[1,0..2,0]`, `[2,0..3,0]`, `[3,0..4,0]`, `[4,0..5,0]`, `[5,0..6,8] см`.

Clipping is performed at the level of the shader Cycles only for **Camera Ray** (`Light Path -> Is Camera Ray`): the camera sees strictly its `[z_min, z_max]`, a the `light` (Heavenly Light/ AO) passage sees **whole 3D carpet**, so the lower layers get a physically authentic shading from the upper leaves.

Post-employment Python:
- uniform color calibration to the average color of the meadow (the composite of `5..0` slices when viewed from above coincides with the average linear color with the `sward`);
- alpha-weighted linear light average of mips + dilatation of RGB into transparent pixels at each mip level (removes dark edges when filtered DXT5);
-  `slice_N_albedo.dds` (DXT5 RGBA) is recorded for each slice, and `slice_N_normal.dds` (DXT5nm).

### 5.2. Shader of virtual layers (`grass_layers.glsl`)
When the material is `BK_CARPET`, `sward == true` and the distance to the camera `d < 10 м` (full depth at `0..6 м`, smooth decline `6..10 м`):
1. Build local tangential basis on the ground plane (`gn`), transfer direction to the `V` camera in a horizontal shift with a gently angle limiter: `offsetPerCm = -viewHoriz / (max(NdotV, 0.0) + 0.30)`.
2. We pass the layers from top to bottom (`i = count-1 .. 1`), shifting UV from the upper layer (0 cm deep, on the plane of the polygon) to the floor (`depthCm` deep), collect the color and normal front-to-back alpha with early output at the time of the test `accA >= 0.96`. The remaining transparency is filled with `slice_0` (dark floor at depth `depthCm`).
3. **Self-shading from the sun:** from the average height of `hitLayer` hit, we make 1–2 samples in the upper layers with a shift over `scene.sunDir` - clover leaves and moss hems cast soft micro-shadows on the lower moss and soil.
4. **Deep AO:** the lower layers are automatically darker in AO (`mix(FloorAo, 1.0, hitFrac)`), roughness matte (`~0.92`).
5. **Smooth joint:**  `6..10 м` depth goes to 0 and the result smoothly mixes with standard `sward` - no seams, on 10+ m the price is zero.

## 6. Acceptance procedure

The volume of the carpet is taken by **pairs of frames and motion clip** (camera rotation around the hero):
- **A/B on the same build and set `meadow-carpet-1`:** `JIVAT_GRASS_CARPET=0` (flat `sward`) vs. `JIVAT_GRASS_CARPET=1` (virtual 6 layers) and checking with current `working-47`.
- **Footage:** `feet` (large under the boots of the hero), `meadow-1`, `meadow-2`, `game-short` (short sod), `bare-low` (bald edge), `game-verge-across` (junction with the road).
- **clip:** `meadow-turn` (full circle of the game camera around the hero - check the smoothness of parallax, no stratification, TAA flicker and seam on 6–10 m).
- **Cost:** separate Ryzen measurement (when Linux Ryzen is available), check the stowage in the 1,5 ms.

## 7. Outcome and adopted version (`meadow-carpet-tripo-1`, 2026-12-08)

Complete archive of intermediate runs, the original PNG, 4K clips (`feet-turn`, `meadow-turn`) and Blender scenes are stored outside git in `~/.local/share/gothic-ai/grass-carpet-archive/` and `~/.local/share/gothic-ai/content-sources/landscape-probe/{tripo-foliage,work/meadow-carpet-tripo}/`.

### Pipeline and models Tripo H3.5
- Burning 6 horizontally Blender Cycles (Metal GPU): [`scripts/content/mesh3d/blender/meadow_carpet.py`](../../../scripts/content/mesh3d/blender/meadow_carpet.py).
- Preparation 4 botanical 4K PBR model **Tripo H3.5** (`v3.5-20261108`, ~4,7–5,0 million triangles → `scatter_lib.blend` instance library over ~65 thousand  4K Color/ORM/NormalGL) — **by explicit decision of the user (2026-12-08)** as an exception highly detailed botanical slice baking source in Cycles (the engine uses only baked DXT5 slices, not generated 3D mesh; exceptions recorded in `AGENTS.md`): [`scripts/content/mesh3d/blender/prepare_tripo_foliage.py`](../../../scripts/content/mesh3d/blender/prepare_tripo_foliage.py) - plantain (`plantain_rosette`), denture dandelion (`dandelion_rosette`), three-leaf clover (`clover_clump`), velvety moss cushion (`moss_cushion`) ([top-up](shots/tripo-top-4.jpg)).
- Set collector with `warm_olive_harmonize` olive calibration, RGB dilatation and alpha-weighted linear mips DXT5 RGBA + DXT5nm: [`scripts/content/landscape_meadow_carpet.py`](../../../scripts/content/landscape_meadow_carpet.py).
- Composition of baked tile 2×2 m (`meadow-carpet-3`): 490 moss cushions, 300 clover bushes, 64 plantain socket 56 dandelion socket, 2 257 dented beams `grass_medium_01`, 2 267 dry stems, 24 micro-stone; cut-cover `100 % → 55,9 % → 49,8 % → 19,9 % → 6,9 % → 2,8 %`; the average linear color of the composite coincided with `meadow_sward` to 4 characters (`0,0896 / 0,0827 / 0,0147`).
  - Preview of 6 slices: [`shots/preview-slabs.jpg`](shots/preview-slabs.jpg)
  - Composite vs. Full Render and 1:1 Near Crop: [`shots/preview-composite.jpg`](shots/preview-composite.jpg)

### Integration into the (engine relevant `main`, G-buffer + Landscape VisBuffer)
- Support for `ground.carpet` in `grassground.h`, `grassdiag.h`, `material.h`, `resources.h`, `resources_textures.cpp`, `drawbuckets.*`, `scene.glsl`, `grass_layers.glsl`, `grass_track.glsl` with switch `JIVAT_GRASS_CARPET=0`.
-  `BucketExtraFlg::BK2_CARPET = 0x400` flag, packed parameters (`Grass::packCarpet`) in free  `BK_GROUND`/`BK_VERGE` slot `BucketGpu::dispParams` ( `BucketGpu` size remains 176 byte); the raymarsh uses explicit gradients `dpdx`/`dpdy`It works the same way in the normal G-bufferand Landscape VisBuffer (`vis_resolve.frag`).
- **Harmonization of the bright greens of 3D flora**  `Jivat/shader/grass/grass_mesh.frag`: green foliage in `grass_flora_mesh/albedo.dds` (`orm.a ≈ 0,89–1,0`, especially the socket of the plantain `tile(1,1)` with `G = 0,290`) relation `G/R = 2,27..3,76` it was clearly out in the background of a warm olive meadow (`G/R = 0,75`). The `isGreen = texO.a` mask added a shift of excess green (`gOver = max(G - 1,05*R, 0)`) to the warm olive chlorophyll and soft ceiling brightness (`lumaCap` above `0,10`); the petals of chamomile, butterflies and cornflowers (`texO.a ≈ 0,02–0,13`) remained intact. The proportion of pixels that are "acid green" fell from `8,98 %` to `0,27 %`.

### Checks and adopted A/B (Mac M1 Pro / Metal, `NEWWORLD.ZEN`, `meadow-carpet-3`)
- `gothic-grass-test`: **23 142 824** checks passed (including `ground.carpet` and `packCarpet` in the `grass_cover_test.cpp`).
- `python3 scripts/check.py run`: **17 passed**.
- Metal pipeline cache: **214** pipelines, `failures=0`, 3D PBR flora `grass_flora_mesh` active (`105 899` vertices).
-  A/B (`JIVAT_GRASS_CARPET=0` vs. `1` + 3D flora harmonisation):
  - Top underfoot: [`shots/feet-final-ab.jpg`](shots/feet-final-ab.jpg) · 1:1 macro [`shots/feet-final-macro.jpg`](shots/feet-final-macro.jpg)
  - Low angles on boots and chamomiles: [`shots/feet-low-final-ab.jpg`](shots/feet-low-final-ab.jpg)
  - Evening lights: [`shots/feet-eve-final-ab.jpg`](shots/feet-eve-final-ab.jpg)
  - Playing camera along the road: [`shots/meadow-1-final-ab.jpg`](shots/meadow-1-final-ab.jpg)
  - Harmonization of greenery (before/after): [`shots/harmony-before-after.jpg`](shots/harmony-before-after.jpg)
- **Acceptance and installation (2026-12-08):** result accepted by the user; 12 DDS- `materials/meadow_carpet/slice_{0..5}_{albedo,normal}.dds` and `ground.carpet` slices in `NW_NATURE_WALDBODEN_03.TGA` are set to `~/.local/share/gothic-ai/content` and fixed in [`data/content/manifest.json`](../../../data/content/manifest.json) as a component of `meadow-carpet-tripo-1` (`accepted`, `compare_install.py`  0).
- Measurement of the exact price of Ryzen RTX 3080 (`perf-meadow.bench`) remained a step  Linux Ryzen returns to the network ( `JIVAT_GRASS_CARPET=0` switch saved).
