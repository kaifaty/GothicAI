# Flora pipeline from concepts and photogrammetry to the game with a 3-stage evaluation

Status: working, 2026-12-07. It was built by analogy with [head-line NPC](npc-pipeline.md) (`build_ict_head.py` + `verify_likeness.py` + `gothic-likeness`).

## How it works now

Offline flora assembly lives in [`scripts/content/flora/`](../scripts/content/flora/) and is collected by one `build_flora.py` command on a recipe `flora.json`.  **two-output formats** and **generation** are supported, and installation in the content directory is closed **3-layer-on** (`verify_flora.py`):

| What | Location | State |
|---|---|---|
| Single orchestrator with a step skip and gate critic | [`scripts/content/flora/build_flora.py`](../scripts/content/flora/build_flora.py), [`flora_recipe.py`](../scripts/content/flora/flora_recipe.py) | it works for `target: "grass_pack"` and `target: "vob"` |
| Studio reference clipping (2D-background polynom + contact shadow) | [`scripts/content/flora/cutout_ref.py`](../scripts/content/flora/cutout_ref.py) | works (`--strip-shadow`, holds studio gradients and light tubers without eating out) |
| Route A: TRELLIS.2-4B (`1024_cascade`) + optional refain `Direct3D-V3` + 2 stage QEM | `generate_trellis.py` (`dev-ubuntu`) + [`refine_direct3d_v3.py`](../scripts/content/flora/refine_direct3d_v3.py) + [`simplify_qem.py`](../scripts/content/flora/simplify_qem.py) + [`build_flora_mesh_pack.py`](../scripts/content/grass/build_flora_mesh_pack.py) + [`bake_vob_pbr.py`](../scripts/content/flora/bake_vob_pbr.py) | (`refiner: "direct3d_v3"` in `flora.json`: 100% MIT latent-free SDF `512→1024`, ~5–8 GB peak VRAM, `CuMesh 40k` → Blender QEM + GPU `cuBVH` PBR bake for the `grass_pack` and single `vob` with real-world transfer `roughness`) |
|  B route: openwork 3D plants + real macro-photoscans | [`scripts/content/grass/build_lacy_species.py`](../scripts/content/grass/build_lacy_species.py) | working (`0 discard`, 4 stripes of photoscans, multi-scale Sobel normal + micro-AO) |
| Export of individual vob plants (GLB + DDS + JSON) | [`scripts/content/flora/export_vob.py`](../scripts/content/flora/export_vob.py) | working (pure NumPy glTF 2.0 writer, DXT5nm with green channel inversion under Jivat,  `"two_sided": "flip"\|"off"` string, `min_y_m` exact pivot, optional cleaning of torn fragments `clean_shards`) |
| Safe installation with `meshes.json` fusion and `materials.json` | [`scripts/content/flora/flora_install.py`](../scripts/content/flora/flora_install.py) | (`--dry` works without recording) |
| 3-layer-criticism | [`flora_verify_geom.py`](../scripts/content/flora/flora_verify_geom.py), [`flora_render_sheet.py`](../scripts/content/flora/flora_render_sheet.py), [`verify_flora.py`](../scripts/content/flora/verify_flora.py) | work; calibrated on real iterations `v2..v5` |
| Universal DINOv2 Critic in `gothic-likeness` (`0 МБ` superfluous VRAM) | `POST /compare-dino` in [`likeness-service/`](../likeness-service/README.md) | deployed `dev-ubuntu:47836` |

Checking without GPU and Blender: `uv run --no-project --with pytest --with numpy --with pillow --with scipy pytest -q scripts/content/flora/test_flora_pipeline.py` (8 tests) and `cd likeness-service && uv run --locked pytest -q` (4 tests).

Limitations:
- The steps of 3D (`TRELLIS.2`, `Direct3D-V3`) and GPU bakes (`build_flora_mesh_pack.py`, `bake_vob_pbr.py`) are executed on `dev-ubuntu` (RTX 3090);  `lacy_photo` runs from zero to the `.glb` + `.dds` locally installed.
- Layer 3 (VLMcritic `--vlm`) optional and requires external vision-endpoint (`GOTHIC_FLORA_VLM_URL` / `OPENAI_API_KEY`); without it, the correct omission is made, and the decision is made by the 1 layers and 2.

---

## Pipeline circuit

| Step | What's going on | Than |
|---|---|---|
| 1. Cutting | Removal of studio background and contact shadow at the base so that (the shadow does not turn into a "pancake" under the socket) | `cutout_ref.py --strip-shadow` |
| 2. Generation 3D | **Route A** (`trellis2`): flowers, broadleafs, bushes, mushrooms, herbs on `dev-ubuntu`. **Route B** (`lacy_photo`): ferns, cereals, sedge with hundreds of separate feathers / scales | `generate_trellis.py` or `build_lacy_species.py` |
| 2b. Refine geometry (opts.) | `"refiner": "direct3d_v3"` — it runs the raw `TRELLIS.2` bag through `Direct3D-V3` (MIT, `--coarse-mesh`, `512→1024`, without VecShape/Qwen), returns to the `TRELLIS.2` coordinate system and transfers it to the native PBR (`color`, `roughness`) | `refine_direct3d_v3.py` (`dev-ubuntu`, `.venv-direct3d-v3`) |
| 3. Simplification (2-stage QEM) | GPU `CuMesh.simplify(40k)` +  Blender consecutive Garland-Heckbert QEM in `LOD0` (`5.4k`) and `LOD1` (`2.2k`) | `simplify_qem.py` |
| 4. Baking and packaging | For `grass_pack`: 4K atlas + `GFLM` `meshes.bin` + 4K DXT1/DXT5 DDS. For `vob`: GPU `cuBVH` 1024 PBR bake (`bake_vob_pbr.py`) → `meshes/<slug>/model.glb` + DXT1/DXT5nm DDS + `meshes.json`/`materials.json` | `build_flora_mesh_pack.py` / `bake_vob_pbr.py` + `export_vob.py` |
| 5. 3-layer-critic | 1) CPU 3D/LOD/PBR-validator + autodiagnostics; 2) 6- `flora_audit_sheet.jpg` panel in Blender + `POST /compare-dino` (`DINOv2-small`, silhouette, CIELAB); 3) optional `--vlm` | `flora_render_sheet.py`, `verify_flora.py` |
| 6. Installation | Confluence in `JIVAT_CONTENT` (blocked in `FAIL` without criticism `--force`) | `flora_install.py` |

---

## 3-layer-critic (`verify_flora.py`)

 `verify_likeness.py` and `ict_verify_geom.py` mirror: `flora_report.json`, `flora_report.md` and 6 panel `flora_audit_sheet.jpg` (`Concept/Ref | 3D Front | 3D Side 90° / 3D Top-Down 82° | 2x Macro | Forest Shade`) with a plaque of verdict.

1. **Layer 1 - Local CPU 3D/LOD/PBR-validator (`flora_verify_geom.py`, ~1–2 s):**
   - `floating_air_island_frac` (`<= 0.08`, FAIL `> 0.16`, spatial weld `2%` diagonal) → diagnosis of **`SWITCH_TO_LACY_ROUTE`** (catch flakes torn in the air TRELLIS.2).
   - `thickness_3d_ratio`, `normal_3d_spread` → **`FLAT_GEOMETRY_COLLAPSE`** (catches flat cards and flattened leaves).
   - `floor_slab_frac` (`<= 0.06`, FAIL `> 0.14`) → **`RECUTOUT_REF_SHADOW`** (catches beige "pancake" shadows under the socket).
   - `root_gap_frac` → **`FIX_ROOT_GROUNDING`**.
   - `lod1_height_retention`, `lod1_width_retention` → **`USE_TWO_STAGE_QEM`** (catcher collapse stems).
   - `bake_black_miss_frac`, `neutral_grey_bg_frac`, `albedo_srgb_mean_low`, `neon_green_frac`, `albedo_micro_contrast`, `normal_relief_rms`, `orm_ao_mean_low`, `flower_harmony_leak` → **`REBAKE_ZERO_MISS_BVH`**, **`CLEAN_SCAN_MASK`**, **`CALIBRATE_UNLIT_ALBEDO`**, **`DESATURATE_GOTHIC_PALETTE`**, **`UPGRADE_TO_PHOTO_SCANS`**, **`MASK_PETAL_HARMONY`**.
2. ** 2 layer – Neuro-critic of similarity (`POST /compare-dino` to `dev-ubuntu:47836`, `0 МБ` superfluous VRAM):**
   - Uses already downloaded `facebook/dinov2-small` from `gothic-likeness` (without face detector): `dinov2_global_cls` (`>= 0.62`, FAIL `< 0.48`), `dinov2_patch_fg`, `dinov2_top_canopy`, `silhouette_iou`, `silhouette_aspect_dev`, `silhouette_fill_diff`, `palette_delta_e`, `palette_chroma_de`.
3. ** 3 Layer – Optional VLM Critic (`--vlm`):**
   - Sends 6 panel `flora_audit_sheet.jpg` and numerical summary of 1–2 layers to OpenAI-compatible vision endpoint with botanical rubric (volume 3D, fragments, plastic vs organic, Gothic palette) → JSON `verdict`, `scores`, `defects[]`, `fix_plan[]`.

---

## Example of `flora.json` recipe and command

```json
{
  "target": "vob",
  "name": "nw_nature_fern_01",
  "scans_dir": "./scans",
  "species": [
    {
      "name": "fern",
      "route": "lacy_photo",
      "visual": "NW_NATURE_FERN_01",
      "slug": "flora-woodland-fern",
      "height_m": 0.92,
      "bury_frac": 0.08,
      "two_sided": true
    }
  ]
}
```

```bash
# Assembly, 6 panel criticism and installation (when PASS/WARN)
uv run --no-project --with numpy --with pillow --with scipy \
  python scripts/content/flora/build_flora.py flora.json /tmp/flora-work ~/.local/share/gothic-ai/content \
    --render-sheet --install

# Checking one type of GFLM pack with a DINOv2 critic dev-ubuntu
uv run --no-project --with numpy --with pillow --with scipy \
  python scripts/content/flora/verify_flora.py \
    --gflm meshes.bin --species poppy --albedo albedo.png --normal normal.png --orm orm.png \
    --concept poppy.jpg --render-sheet --out /tmp/audit-poppy
```

## Log

- 2026-12-07 — combat run-in of the full pack `GrassField` (`pack_v6`: 8 species via `Direct3D-V3 1024³`, `−24%` vertices `−20%` `meshes.bin`, `+32..63%` UV density) and all **19 gothic herbs collected 2 (`ITPL_*`, 3 202 object)** detected and closed 5  `target: "vob"` pipeline gaps: GPU `cuBVH`  [`bake_vob_pbr.py`](../scripts/content/flora/bake_vob_pbr.py) baser with real-world `roughness` channel transfer (instead of `0.62`),  `export_vob.py` corrects `"two_sided"` type to `"flip"|"off"` string (as required by `Jivat/common/resources_textures.cpp`), added the exact `min_y_m` pivot and cleaning of the torn fragments of `clean_shards`, in `cutout_ref.py` the clipping is translated into 2D polyne of the studio gradient  `build_flora.py` has fixed the `generate_trellis.py` call flags and the `vertices`/`faces` keys in `simplify_qem.py`.
- 2026-12-07 — conducted a A/B pilot and built-in optional stage `"refiner": "direct3d_v3"` ([`refine_direct3d_v3.py`](../scripts/content/flora/refine_direct3d_v3.py), `dev-ubuntu` `.venv-direct3d-v3`,  `~/gothic-ai/mesh3d/models/Direct3D-V3/`)weight: `DINOv3 → 512 → 1024` step-by-step streaming keeps VRAM peaking at `5,6–6,1 ГБ` (`69–81 с`/plant);  `plantain` and `poppy` increased the density of UV (`+55–60%`), `normal_relief_rms` (`+8–13%`) and silhouette `IoU` (`poppy`: `0.348 → 0.444`, `DINOv2 cls`: `0.716 → 0.730`).
- 2026-12-07 — A single pipeline of flora (`scripts/content/flora/`) for `GrassField` packs and individual Gothic vob plants was assembled  `POST /compare-dino` added to `likeness-service/` (`0 МБ` superfluous VRAM) and 3-layer critic (`flora_verify_geom.py` + `flora_render_sheet.py` + `verify_flora.py`), calibrated on real iterations `v2..v5` ([calibration](../reports/content/2026-12-07-flora-pipeline/README.md)).
