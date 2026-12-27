# 3D-watermaster and coastal flora (`AquaticField` + Blender 5.x)

Date: 2026-12-04<br>
Branch: `feat/aquatic-flora-3d`<br>
Linkage to plans: [GrassAuto v2 + AquaticFlora](../../render-features/2026-12-04-grass-auto-v2/README.md), [pipeline](../../../docs/remaster-pipeline.md), [squash GLB](../../../docs/own-content-meshes.md).

## 1. Purpose and architectural approach (`AquaticField`)

Remove outdated flat 2002 models of the year (32–100 triangles, X bud cards, blurred 128×128 lilies with painted black branches, 28-centimeter pyramids of duckweed `NW_NATURE_DUCKWEED_*` and angular flat reed in) the waters of Khorinis, Rudniki Valley and Yarkendar – retaining **`0` B binary assets in git** and full compatibility with wave/waterfall physics and discrepancy under the hero (`AquaticFlora` from the PR #2031).

### Why not 1-l-1 replacement of composite clusters, and `AquaticField`
In the original `.ZEN`-Gothic worlds composite water voboften **overlapping in world coordinates** (e.g. in Lake Xardasa `NW_NATURE_WATERGRASS_02_100P` superimposed `NW_NATURE_WATERLILI_RED_32P`, two-way `NW_NATURE_WATERLILI_WHITE_32P` they overlap each other, and the mats duckling `NW_NATURE_DUCKWEED_72P` they sit on different shores at different heights `Y`). Replacement 1-l-1 composite 10- meter mix inevitably leads to the germination of grass through the leaves of the water lilies and the mutual intersection of leaves from neighboring vobow.

The system is built in two clean layers:
1. **Compact library of singles 3D-species in Blender 5.x (`OWN_AQ_*`, ~340 KB total for all 13 GLB):**
   - Each species is modelled separately around the `(0, 0, 0)` with an accurate `Y = 0` waterline and a rigorously verified maximum horizontal departure `R_geom`.
   - All bundles of sedge, horn, coastal bush and `NW_NATURE_PLANT_02` socket are built through **monotonous, non-intersecting concentric tiers (`_add_monotonic_rosette`)** - the leaves do not intersect even inside the same bush.
2. **World ecosystem planner with 3-level spatial deconfliction (`Jivat/common/graphics/aquaticfield.{h,cpp}`, clean layer `platform`):**
   - When `OWN_AQ_*` packet is present in `JIVAT_CONTENT`, it intercepts 7 composite water vob's as **biotope** (hiding the old compound mesh according to the `HouseLamps::adoptFlame`, with instant return at `aquatic off`) and synchronizes all the neighboring biotopes of the world in a single 2D `SpatialHash` (`ячейка 200 см`):
     - ** 1 (layer hard obstacles):** falling bowls (`WaterfallSystem::plungeCircles()`), single outlets `NW_NATURE_PLANT_02` (`R = 122 см`), and cliffs and shores by `physics->rayStatic` (center check and 4 points of the leaf rim).
     - ** 2 (high vertical coastal grass):** `OWN_AQ_SEDGE_TUSSOCK`, `OWN_AQ_CATTAIL_CLUMP`, `OWN_AQ_WATER_BUSH`. Each beam reserves **full horizontal flight of leaves `R_geom` + swing stock from the wind `14 см`** (exceeds the peak shift of `11,5 см` to `aquatic_flora.glsl`) + the gap between the beams (`8 см`) - zero mutual crosses of the grass.
     - ** 3 (layer floating lotuses, buds and leaves of water lilies):** `OWN_AQ_LOTUS_{WHITE,RED}`, `OWN_AQ_LOTUS_BUD_{WHITE,RED}`, `OWN_AQ_LILYPAD_{A,B,C}`. Placed **strictly outside the zones of all layers 1/2/3 everyone vobow** (`зазор 6 см` to grass over wind buffer → `>= 23 см` of pure water from the tip of the blade of grass to the rim of the water lilies; `>= 8 см` between any two leaves) and planted on **precise local `waterY` from `WaterShore::sampleFromTris`** (`waterY + 2,2 см`, `+1,4 см` in = `+3,6 см` shader on the) meniscus - no hardcode `padY` for all three worlds.
   - **Dickle (`NW_NATURE_DUCKWEED_{72P,144P}`):** planar organic mats with `Y = 0` in GLB are bound to `AquaticField` to precise local `waterY + 0,6 см` (strictly below all the leaves of the water lilies in any wave phase and on any shore).

Additionally, pure `512²–1024²` DXT5 PBR cutouts (without black branches) for 3 materials are generated baked directly into the world's baked buckets (`NW_MISC_SEEROSE_01.TGA`, `NW_MISC_SEEROSE_BLUETE_{WEISS,ROT}_01.TGA`, e.g. 2 waterfall `6_-5`/`6_-4`).

## 2. Tools and package assembly

All the sources are in [`scripts/content/aquatic/`](../../../scripts/content/aquatic/):
- [`aquatic_pbr.py`](../../../scripts/content/aquatic/aquatic_pbr.py) —  sRGB/DXT5nm/ORM Procedural 10 DDS (7 Opaque DXT1 for 3D geometry + 3 cut-out DXT5 s `cutout_mip_chain` for world chunks).
- [`aquatic_flora_gen.py`](../../../scripts/content/aquatic/aquatic_flora_gen.py) — pure `bmesh`generator Blender 5.x precise-transformation  `g2b(gx, gy, gz) = (-gx, -gz, gy)` axes (ideal round-trip with `export_yup=True` and `(-x, y, z)*100` in `common/gltfmesh.cpp`),  `SINGLE_SPECIES_MAX_REACH_M` radius check and mode `--preview-dir`.
- [`aquatic_flora_content.py`](../../../scripts/content/aquatic/aquatic_flora_content.py) — end-to-end packet assembler, GLB (`POSITION`/`NORMAL`/`TEXCOORD_0`,  `<= 65535` limit, check the radius of `max_horiz_extent`,  `alphaMode=MASK` patch for `NW_MISC_DUCKWEED_01`) and secure `meshes/meshes.json` (`{"glb": ...}`) and `materials/materials.json` merging with cleaning of outdated composite keys.
- [`test_aquatic_flora_gen.py`](../../../scripts/content/aquatic/test_aquatic_flora_gen.py) — unit-test `content` (`scripts/check.py`).

Assembly command to target catalog `JIVAT_CONTENT`:
```bash
uv run --with numpy --with scipy python3 scripts/content/aquatic/aquatic_flora_content.py \
  --out-dir ~/.local/share/gothic-ai/content-staging/aquatic-flora
```

## 3.  13 3D Mesh Library (`OWN_AQ_*` + 3 Direct Asset)

| Mesh (`.glb`) | Top. /tr. | Max, out `R` | Size GLB | Purpose |
|---|---:|---:|---:|---|
| `OWN_AQ_LILYPAD_A` / `B` / `C` | `402` / `676` | `0,94–0,98 м` (norm. `<= 1,00 м`) | `18 КБ` × 3 | 3 variant of the 44-segment sheet of the water lilies with a narrow V-neck, a curved edge and a thin underwater stem |
| `OWN_AQ_LOTUS_WHITE` / `RED` | `1 322` / `1 724` | `0,29–0,30 м` (`<= 0,32 м`) | `54 КБ` × 2 | 3-tiered 3D lotus flower (22 double-curved petal, 4 sepal, golden core and 23 stamens) |
| `OWN_AQ_LOTUS_BUD_WHITE` / `RED` | `302` / `396` | `0,10 м` (`<= 0,14 м`) | `13 КБ` × 2 | Half-opened lotus bud with stem |
| `OWN_AQ_SEDGE_TUSSOCK` | `662` / `832` | `0,64 м` (`<= 0,65 м`) | `26 КБ` | Single heap of thin V-ribbed water sedge (3 monotone non-overlapping layer + 2 stem of the sednik, underwater roots `-1,04 м`) |
| `OWN_AQ_CATTAIL_CLUMP` | `839` / `1 112` | `0,66 м` (`<= 0,68 м`) | `34 КБ` | Single bundle of reed with 3 velvet 3D horn cobs *Typha* and 3 monotone leaf tiers |
| `OWN_AQ_WATER_BUSH` | `638` / `800` | `0,76 м` (`<= 0,78 м`) | `26 КБ` | Single broadleaf coastal bush (3 monotone tiers + 2 stems) |
| `NW_NATURE_PLANT_02` | `630` / `756` | `1,09 м` (`<= 1,15 м`) | `25 КБ` | Direct replacement of single socket of air/iris (3 monotone tiers, zero intersections) + is recorded as an obstacle layer 1 (`R = 122 см`) |
| `NW_NATURE_DUCKWEED_72P` | `684` / `972` | `Y = 0,0 м` | `28 КБ` | 9 flat organic duckweed mats (`alphaMode=MASK`) tied to the local `AquaticField`  `waterY + 0,6 см` |
| `NW_NATURE_DUCKWEED_144P` | `1 368` / `1 944` | `Y = 0,0 м` | `55 КБ` | 18 flat organic duckweed mats (`alphaMode=MASK`) tied to the local `AquaticField`  `waterY + 0,6 см` |

## 4. Engine communication (`platform` + `StaticObj`)

- [`Jivat/common/graphics/aquaticfield.{h,cpp}`](../../../Jivat/common/graphics/aquaticfield.h) ( `platform`)layer: deterministic `AquaticField::plan(...)`, 3-level 2D `SpatialHash`, adaptation of 7 composite biotopes bypassing waterfall bowls and `NW_NATURE_PLANT_02`, binding duckweed to `WaterShore::sampleFromTris`, controlling `MeshObjects::Mesh` instances and switching `aquatic on|off` / `JIVAT_AQUATIC_FIELD=0|1`. In the absence of a `OWN_AQ_*` packet in `JIVAT_CONTENT`, no interference with the scene (0 overhead, net vanilla rollback).
- [`Jivat/common/graphics/watershore.{h,cpp}`](../../../Jivat/common/graphics/watershore.h):  read-only stream-safe `dataVersion()`, `collectTris(...)` and pure CPU function `sampleFromTris(...)` for accurate `waterY` and shore distance determination.
- [`Jivat/common/graphics/waterfalls.{h,cpp}`](../../../Jivat/common/graphics/waterfalls.h):  `dataVersion()` and `plungeCircles()` added to eliminate water lilies from falls.
- [`Jivat/common/graphics/worldview.{h,cpp}`](../../../Jivat/common/graphics/worldview.h)  [`Jivat/common/world/objects/staticobj.{h,cpp}`](../../../Jivat/common/world/objects/staticobj.cpp): Connecting `AquaticField` to the `HouseLamps` (0 growth hot file pattern `debt.py`).
- [`Jivat/common/graphics/aquaticflora.h`](../../../Jivat/common/graphics/aquaticflora.h), [`Jivat/shader/materials/aquatic_flora.glsl`](../../../Jivat/shader/materials/aquatic_flora.glsl), [`Jivat/shader/materials/main_gbuffer.frag`](../../../Jivat/shader/materials/main_gbuffer.frag):  `"LOTUS"`/`"CATTAIL"` tokens, synchronized wave swing (`1,65 см`) with layer-by-layer dilution of duckweed (`0,0 см`) and water lilies (`+1,4 см`), preserving vertex physics for `BK_MATERIAL_MAPS`.

## 5. Visual reception and measurement

### Iterations of visual verification (Blender Workbench + 1920×1080 on the Ryzen RTX 3080)
- **Circle 1–2 (compound clusters):** central puncture of leaves, white coastal foam on water lilies (`waterY = 3977,9 см` in `4_-4.glb`) and pyramids of duckweed `NW_NATURE_DUCKWEED_*` over water lilies are eliminated.
- ** 3–4 Circle (transition to `AquaticField` after user review):** detected germination of the sedge through red water lilies in the overlap zone `NW_NATURE_WATERGRASS_02_100P` × `NW_NATURE_WATERLILI_RED_32P` and local peeping of the duckweed due to the difference `Y` vob's duckweed (`3989,7` vs `3991,6 см`). Implemented `AquaticField` with 3-level deconfliction, strictly monotonous non-overlapping tiers inside the bundles, binding and water lilies (`+2,2 см`), and duckweed (`+0,6 см`) to precise local `WaterShore::sampleFromTris`, as well as refined stems.
- **Final lap 5 (1080p + lively MP4 `xardas_3d_live.mp4`):**  **753–775 instances** (249–271 coastal + 504 floating) on 78 biotopes planned in Khorinis. From all angles of Lake Xardasa (`xardas_closeup`, `xardas_macro`, `xardas_overview`, `xardas_red`, `xardas_red_zone`) — **0 intersections of sedge with water lilies, 0 intersections of leaves inside bundles, 0 intersections of water lilies from neighboring vob's and 0 duckweed over water lilies**.

### Productivity on the RTX 3080 (`2560×1440`, `quiet`, `JIVAT_GPU_PASSES=1`)

| Scene (`aquatic_3d_perf.bench`, `2560×1440`) | `GBuffer` p50 | `GWater` p50 | `TOTAL_GPU` p50 | GPU-FPS | Staffing |
|---|---:|---:|---:|---:|---:|
| Lake Xardasa, survey (`off` — 2002 meddles) | `0,191 мс` | `1,082 мс` | `11,519 мс` | `~86,8` | `120` |
| Lake Xardasa, review (`on` — `AquaticField` 3D + PBR) | `0,840 мс` (`+0,649`) | `1,246 мс` | `13,506 мс` (`+1,987`) | `~74,0` | `120` |
| Lake Xardasa, close-up (`off`) | `0,172 мс` | `1,090 мс` | `9,183 мс` | `~108,9` | `128` |
| Lake Xardasa, close-up (`on` — `AquaticField` 3D + PBR) | `0,747 мс` (`+0,575`) | `1,203 мс` | `11,064 мс` (`+1,881`) | `~90,4` | `128` |

- On my family **2560×1440** with RT + GI + 6-way FLIP Waterfall `AquaticField` is faster previous monolithic clusters on `GBuffer` (`0,747 мс` vs. `0,858 мс` in close-up `90,4` GPU-FPS vs. `87,7`), `WorldPreFrame` on CPU adds just `+0,076 мс` (`0,155 → 0,231 мс`), a total size GLB- the package has decreased in **13 once** (`~340 КБ` instead `~4,5 МБ`).

### Checks
- `gothic-taa-test`: `passed: true`, **`15 774` check-up** (including `aquaticFieldMath()`: classifiers, `WaterShore::sampleFromTris`, no pair intersections in 5 overlapping biotopes + waterfall bowl + `NW_NATURE_PLANT_02` + dry boulder, wind swing buffer, determinism when rearranging load order).
- `scripts/check.py run`: `5 passed` (`scripts/content/aquatic/test_aquatic_flora_gen.py`, group `content`).
- `engine-platform-link` (`25/25 platform`), `engine-rpg-link` (`26/26 platform|rpg`), `engine_layers.py check` (`0` new violations,) `debt.py check` (`0` growth), `scripts/island.sh` (layer `platform`).
