# 3D-wood-brush (`ForestField` + Blender 5.x)

Date: 2026-12-04<br>
Branch: `feat/forest-flora-3d`<br>
Linkage to plans: [landscape](../../../docs/landscape-plan.md), [modern-level graphics](../../../docs/graphics-plan.md), [3D-water-flora `AquaticField`](../aquatic-flora/README.md), [pipeline](../../../docs/remaster-pipeline.md).

## 1. Research three (questions before implementation)

### 1.1. How it looks and works in the game (base census `NEWWORLD` / `OLDWORLD` / `ADDONWORLD`)
Complete census of static vobThe base showed **`5 424` forest-bush, fern and high-grass** (and **`712` pairs of overlapping ground bushes closer `2,2 м`** only `NEWWORLD` - right down to 29 superimposed on top of each other `NW_NATURE_BUSH_300P` within a radius of 9 m near the road from the Xardas Tower):

| Group/Visual | NW | OW | AW | Totally | Orig. | Orig. dimensions (m) | Conflict `cd_static` |
|---|---:|---:|---:|---:|---:|---|---:|
| `NW_NATURE_GRASSGROUP_01` | 688 | 63 | 174 | **925** | 40 | 7,3 × 2,2 × 6,9 | 2 / 688 |
| `NW_NATURE_BUSH_120P` | 690 | 0 | 116 | **806** | 120 | 3,7 × 4,2 × 7,4 (stretched) | 13 / 690 |
| `NW_NATURE_FARNTEPPICH_306P` | 565 | 0 | 211 | **776** | 306 | 11,9 × 3,0 × 15,2 (carpet) | 0 |
| `NW_NATURE_FARN_102P` | 101 | 114 | 303 | **518** | 102 | 4,4 × 1,6 × 4,2 | 0 |
| `OW_NATURE_BUSH_02` | 104 | 229 | 51 | **384** | 400 | 6,1 × 1,4 × 4,9 | 0 |
| `NW_NATURE_FARN_SMALL_102P` | 121 | 0 | 120 | **241** | 102 | 4,4 × 1,5 × 4,2 | 0 |
| `OW_NATURE_BUSH_01` | 92 | 131 | 0 | **223** | 20 | 2,0 × 2,6 × 2,5 | 0 |
| `NW_NATURE_LONG_BUSH_360P` | 156 | 0 | 63 | **219** | 360 | 6,6 × 4,2 × 16,2 (fence) | 0 |
| `NW_NATURE_FARN_BIG_01` | 91 | 0 | 119 | **210** | 216 | 4,9 × 2,3 × 5,0 | 0 |
| `NW_NATURE_BUSH_25P` | 168 | 5 | 4 | **177** | 26 | 4,8 × 5,4 × 3,5 (growth) | 0 |
| `OW_LOB_BUSH_V5` | 39 | 132 | 0 | **171** | 48 | 1,3 × 1,9 × 1,3 | 0 |
| `NW_NATURE_BUSH_56P` | 164 | 0 | 4 | **168** | 56 | 2,4 × 2,0 × 3,4 | 0 |
| `NW_NATURE_BUSH_300P` | 115 | 12 | 3 | **130** | 320 | 3,1 × 1,5 × 2,8 | 0 |
| `OW_LOB_BUSH_V7` | 0 | 112 | 0 | **112** | 98 | 3,7 × 1,7 × 3,8 | 0 |
| `NW_NATURE_FARNTEPPICH_612P` | 72 | 3 | 15 | **90** | 612 | 9,9 × 2,2 × 14,9 (carpet) | 0 |
| `NW_NATURE_PLANT_03` | 79 | 0 | 0 | **79** | 112 | 4,9 × 1,9 × 4,6 | 0 |
| `OW_LOB_BUSH_V8` | 0 | 76 | 0 | **76** | 80 | 3,3 × 0,4 × 1,7 | 0 |
| `NW_NATURE_BUSH_60P` | 63 | 0 | 2 | **65** | 60 | 1,5 × 2,0 × 2,1 | 0 |
| `OW_LOB_BUSH_V4` | 0 | 45 | 0 | **45** | 48 | 1,3 × 1,7 × 1,3 | 0 |
| `NW_NATURE_BUSH_01` | 29 | 0 | 11 | **40** | 235 | 2,3 × 1,7 × 1,9 | 0 |

The main defects of the 2002 year: flat crossed X cards (20–120 triangles) with cloudy 1-bit alpha mass overlap of bushes into each other (712 pairs in Khorinis) and hanging edges of wide 15-meter `FARNTEPPICH`/`LONG_BUSH` carpets over slopes.

### 1.2. How do modern engines solve it and what are the traps
- **Volume geometry instead of alpha cards (UE5 / KCD II / Witcher 3 Next-Gen):** real 3D branches of dark crust + convex/curved 3D leaves and cirrus 3D wai ferns (opaque DXT1, zero alpha-test overdraw, clear shadows VSM and stable TAA without flickering edges).
- ** 1 Trap – Mutual Sprouting "and Putting":** in Gothic, the designer often put 5–29 bushes in one place. Solution of the world 3-level 2D `SpatialHash` (`ForestField` modeled on `AquaticField`) with oriented ellipses biotopes (`rx, rz, yaw` for hedges `LONG_BUSH_360P`/`BUSH_120P`) to prevent redundant copies from sprouting into each other.
- ** 2 trap – hovering on slopes and spawns on roofs/in water/in tree trunks:** each single instance is planted on the exact relief of `physics->rayStatic` with a check of normal (`normal.y >= 0,58`), height difference from the original vob (`<= 260 см`), excluding water (`WaterShore::sampleFromTris`) and obstacles to the 1 (layer tree trunks `R = 75 см`).
- ** 3 Trap – collision of rare impassable bushes:** 15  5 424 vob's have `cd_static=1`; we do not touch them, maintaining 100 % of the original passability.

### 1.3. What is our engine (`platform`) and what gap we close
- **Already:** `VisualObjects` GPU-instantation and HiZ/frustration-cutting; `FoliageAuto` + `foliageAutoBend` (`shader/materials/foliage_tree.glsl`) with zero root displacement, wind waves, leaf flutter, wind attenuation on `75–120 м`, sunshine (SSS) and precise vectors of motion TAA; `WaterShore::sampleFromTris`; `StaticObj` interception (`HouseLamps` / `AquaticField`).
- **Space (2 lines):** `resources_textures.cpp` reading `"foliage": {"anchor": ...}` from `materials.json` accept `"tree"`, `"line"`, `"field"`but not `"auto"` (`FoliageWind::AnchorAuto`). Add `"auto"` to `materials.json` parser so that our PBR materials from bushes and ferns are natively produced `foliageAutoBend`.

## 2. Decision and acceptance architecture

1. **Compact library 12 singles 3D-species in Blender 5.x (`scripts/content/forest/`, `OWN_FF_*`, `0` B binary in git):**
   - 4 species of ferns (`OWN_FF_FERN_WOODLAND`, `OWN_FF_FERN_SMALL`, `OWN_FF_FERN_BRACKEN`, `OWN_FF_FERN_CREEPING`) — 3D-vayi with cirrus leaves in strictly monotonous non-intersecting tiers.
   - 5 species of bushes (`OWN_FF_BUSH_HAZEL`, `OWN_FF_BUSH_LOW`, `OWN_FF_BUSH_BRAMBLE`, `OWN_FF_BUSH_SAPLING`, `OWN_FF_BUSH_CONIFER`) – branched 3D-stabs in non-intersecting sectors + bulk beams of 3D-leaves (DXT1, without alpha-card overdraw).
   - 3 species of forest high grass and grasses (`OWN_FF_GRASS_TUFT_A`, `OWN_FF_GRASS_TUFT_B`, `OWN_FF_HERB_CLUMP`) — V-ribbed bundles in monotonous tiers + forest inflorescences.
2. **Worldwide planner `ForestField` (`Jivat/common/graphics/forestfield.{h,cpp}`, layer `platform`):**
   - Intercepts all 20 types of land bushes/ferns/herbal groups (`cd_static == false`) with  `OWN_FF_*` package in `JIVAT_CONTENT` (in the absence of a package - `0` overhead and 100 % vanilla).
   - Takes into account tree trunks (layer 1), water `WaterShore`, relief and slope on `physics->rayStatic`, deconflicts all bushes (2 layer, with `14 см` wind buffer) and ferns/grasses (3 layer) worldwide.
   - Total `foliageAuto=0` / `bench foliage auto off` is turned off or `JIVAT_FOREST_FIELD=0`.
3. **Acceptance criteria:**
   - Unit tests C++ (`gothic-taa-test`: `forestFieldMath()`, 0 paired intersections on superimposed bush biotopes + ferns + trees + water + steep slopes, determinism) and Python (`scripts/content/forest/test_forest_flora_gen.py`).
   - Blender Workbench-preview of each single species (checking the silhouette, branches, leaves and the absence of internal intersections).
   - 1080p BOTH FORE Ryzen RTX 3080 at 4 points xardas road (`29726, 2943, -18977` — 36 of superimposed bushes) xardas Valley (`30619, 791, -15279` – bushes + ferns), Lobart Forest (`6561, 494, -8824`) and Oriental Forest (`20348, 1070, 1400` — 6 types of ferns / bushes) + **live MP4 clip of leaf movement in the wind**.
   - Quiet 1440p GPU- Profile (`quiet`, `JIVAT_GPU_PASSES=1`) DE/FOLL ON RTX 3080.
   - Mandatory `engine-platform-link`, `engine-rpg-link`, `scripts/island.sh`, `engine_layers.py check`, `debt.py check`, `scripts/check.py run --all`, green GitHub CI.

## 3. How it works now and the results of measurements

### 3.1. Compact library of single 3D-types (`scripts/content/forest/`, `0` B binary in the git)
 `scripts/content/forest/forest_flora_content.py` generator assembles `JIVAT_CONTENT` 8 procedural PBR DDS sets (4 high-detail `1024×1024` DXT5 atlas with dilatation of edges and `cutout_mip_chain` — `OWN_FOREST_TWIG_HAZEL`, `OWN_FOREST_TWIG_DARK`, `OWN_FOREST_FERN_FROND`, `OWN_FOREST_CONIFER_BOUGH` – and 4 Opaque DXT1 Set `OWN_FOREST_BARK`, `OWN_FOREST_GRASS`, `OWN_FOREST_BLOSSOM`, `OWN_FOREST_BERRY`; all with `"two_sided": "flip"` on leaves/whips, `0,52–0,74` and `"foliage": {"anchor": "auto"}`) roughness, and 12 single 3D mesh in Blender 5.3 (`bmesh`, SpeedTree/KCD2 architecture a real 3D skeleton of tree branches + curved 3D branches with atlas ~1 500–2 200 carved leaves on a bush):

| Key key GLB | Treug. | Tops | Max. radius (limit) | Materials |
|---|---:|---:|---:|---|
| `OWN_FF_FERN_WOODLAND` | 447 | 397 | 1,466 m (≤ 1,48) | `OWN_FOREST_BARK`, `OWN_FOREST_FERN_FROND` |
| `OWN_FF_FERN_SMALL` | 420 | 373 | 1,228 m (≤ 1,25) | `OWN_FOREST_BARK`, `OWN_FOREST_FERN_FROND` |
| `OWN_FF_FERN_BRACKEN` | 380 | 345 | 1,610 m (≤ 1,65) | `OWN_FOREST_BARK`, `OWN_FOREST_FERN_FROND` |
| `OWN_FF_FERN_CREEPING` | 272 | 250 | 0,799 m (≤ 0,86) | `OWN_FOREST_BARK`, `OWN_FOREST_FERN_FROND` |
| `OWN_FF_BUSH_HAZEL` | 1 340 | 1 388 | 1,381 m (≤ 1,45) | `OWN_FOREST_BARK`, `OWN_FOREST_TWIG_HAZEL` |
| `OWN_FF_BUSH_LOW` | 996 | 1 032 | 0,984 m (≤ 1,00) | `OWN_FOREST_BARK`, `OWN_FOREST_TWIG_DARK` |
| `OWN_FF_BUSH_BRAMBLE` | 1 250 | 1 320 | 1,232 m (≤ 1,26) | `OWN_FOREST_BARK`, `OWN_FOREST_TWIG_DARK`, `OWN_FOREST_BERRY` |
| `OWN_FF_BUSH_SAPLING` | 1 566 | 1 620 | 1,469 m (≤ 1,55) | `OWN_FOREST_BARK`, `OWN_FOREST_TWIG_HAZEL` |
| `OWN_FF_BUSH_CONIFER` | 491 | 487 | 0,936 m (≤ 0,98) | `OWN_FOREST_BARK`, `OWN_FOREST_CONIFER_BOUGH` |
| `OWN_FF_GRASS_TUFT_A` | 612 | 544 | 0,761 m (≤ 0,80) | `OWN_FOREST_GRASS` |
| `OWN_FF_GRASS_TUFT_B` | 1 032 | 960 | 0,817 m (≤ 0,84) | `OWN_FOREST_GRASS`, `OWN_FOREST_BLOSSOM` |
| `OWN_FF_HERB_CLUMP` | 480 | 480 | 0,499 m (≤ 0,62) | `OWN_FOREST_TWIG_HAZEL`, `OWN_FOREST_GRASS`, `OWN_FOREST_BLOSSOM` |

In `NEWWORLD`, the `ForestField` scheduler placed **`16 598` deconflicted 3D Instances** (`1 811` of bulk bushes `14 787` ferns/high pots) over **`3 243` biotopes** (19 forest archetypes; 79  `NW_NATURE_PLANT_03` and 15 sheaves of rare `cd_static=1` bushes untouched; 0 crossings of trunks/roots, boulders/logs and water).

### 3.2. Visual fine-tuning journal
- ** 0 (Blender Workbench preview):** caught reset `poly.material_index` at `mesh_data.materials.clear()` (added `EXPECTED_MIN_MATERIALS` validation to the validator), raised blade blades curves to 5 segments.
- **Circle 1–2 (first 1080p-Snapshots in play):** corrected `"two_sided": "flip"` and matte satin roughness (`0,52–0,74`) in the warm olive palette of Khorinis.
- **Circle 3 (transition to AAA atlases `1024×1024` DXT5 + fixes of placement by user review):**
  1. Eliminated the planting of fern on stones / logs: replaced `rayStatic` with landscape `floorRay` (`C_Landscape`,  `STONE`/`WOOD`/`METAL`/`WATER`) ban + `rayStatic(y+8..95 см)` + registration of boulders/logs (`BOULDER`/`ROCK`/`FELS`/`STAMM`, `R = 85 см`) in the layer 1.
  2. Eliminated the circumcision of the leaves of the fern with the ground on the slopes: all the leaf tips of the wai are guaranteed above `Y = +8…10 см` (only the rhizome `-18 см` goes into the ground), the slope is raised to `88%` + compensation for the slope on the radius.
  3. Replaced rare bushes and the "little tree" `OWN_FF_BUSH_SAPLING` lush multi-barreled bulk bushes from the ground itself (`54–76` curved 3D-branches with `1024×1024` DXT5-atlas ~1 500–2 200 carved leaves and berries on the bush with 2–7× fewer triangles!) and anchored the `attempt == 0` attempt strictly in the center of the original bush.
- ** 4 (v5 – exact preservation of the style, size and palette of Khorinis from the measurements of the original):**
  1. The 90% dimensions of all 20 original `.glb` and color statistics (RGB/HSV) of their textures (`NW_NATURE_LEAVE_01/03`: `H ≈ 65°`, `NW_NATURE_FARN_01`: `H ≈ 62°`, Khorinis' warm golden-olive tone; they also discovered that `NW_NATURE_PLANT_03` was a sheaf of golden wheat and excluded it from the plant `ForestField`).
  2. Recalibrated all 4 DXT5 atlas (`OWN_FOREST_TWIG_HAZEL/DARK`, `OWN_FOREST_FERN_FROND` with 23 pairs of finely dissected feathers, etc. `OWN_FOREST_CONIFER_BOUGH`) and `OWN_FOREST_GRASS` under Khorinis' warm olive-gold palette.
  3. The dimensions and silhouettes of 3D-types were brought to the original drooping wide bush `BUSH_HAZEL` (`2,7 × 1,45 м` for `BUSH_300P`), high multi-barreled `BUSH_SAPLING` (`2,6 × 2,85 м` for `BUSH_25P`/`120P`), full-size fountain ferns (`2,1–3,1 м` in size instead of the previous `1,2–1,8 м`), high forest grass `GRASS_TUFT_A/B` (`1,35–1,55 м`).
  4. Transferred single bushes to replace 1-in -1 with inheritance `vob.scale`, removed the invented "settled" ferns around clean bushes and inscribed the centers of hedges (`BUSH_120P`/`LONG_BUSH_360P`) with a indentation on the radius of the bush so that the crown did not climb out onto the roads.
- ** 5 (v6 Circle: Analyzing the root causes by the projection of vob's and restoring 100 % of the volume and heights):**
  1. **Priority for height (`habitatPriority`):**  `NW_NATURE_BUSH_25P` (`5,38 м`) and `BUSH_120P` (`4,23 м`) are now high they are planted before low `BUSH_300P` (`1,47 м`), so that the low neighbor on the left in `X` never displaces the high bush.
  2. **Separation of kernel and crown (`BushCoreRatio = 0,64`, `GroundCoreRatio = 0,56`):** trunks and roots are guaranteed not to intersect, and the extreme branches and feathers of ferns naturally close in the dense initial volume of Gothic; for fallen logs (`STAMM`), the disk radius is reduced to `45 см` (planting from above is still prohibited `floorRay` + `rayStatic`) so that the ferns grow back close to the log.
  3. **Honest 1-in -1 height in Blender:** `OWN_FF_FERN_SMALL` raised from `0,74 м` to `1,23 м` (`FARN_SMALL_102P`), `OWN_FF_FERN_WOODLAND`: `0,96 м` to `1,52 м` (`FARN_102P`/`FARNTEPPICH`), `OWN_FF_FERN_BRACKEN` - up to `2,08 м` (`FARN_BIG_01`), `OWN_FF_BUSH_SAPLING` – up to `4,32 м` (up to `~5,3 м` on `BUSH_25P`).
  4. **Suppression of flat shader `GrassFlora::KindFern`:** when active 3D packet `ForestField` in `grassflora.h` (`Grass::setForestFernsSuppressed`) is turned off half-buried shader ferns of grass ( `KindFlower` flowers and `KindCattail` horns preserved).

### 3.3. Productivity (2560×1440 `quiet`, Ryzen RTX 3080, `JIVAT_GPU_PASSES=1`)
Measured at the densest 6-view point of the Eastern Forest (`19820, 1360, 1920`, `179` of installed 3D frames RT + GI + VSM + TAA):

| The GPU (passage median, ms) | OFF (vanilla cards) | ON (`ForestField` + `content-forest`) | Delta |
|---|---:|---:|---:|
| `GBuffer` | 0,313 | 0,834 | +0,520 |
| `VSM-rendering` | 0,313 | 0,303 | −0,010 |
| `DirectSunLight-VSM` | 0,484 | 0,637 | +0,153 |
| `RT-TLAS` | 0,263 | 0,376 | +0,114 |
| `HiZ-history-depth` | 0,097 | 0,163 | +0,066 |
| `Grass` + `GrassContactMask` *(join together `materials.json`)* | 0,000 | 0,319 | +0,319 |
| **GPU TOTAL** | **6,643 (~150,5 FPS)** | **7,956 (~125,7 FPS)** | **+1,313** *(~+0,99 sms `ForestField`)* |

### 3.4. Checks
- `gothic-taa-test`: `16 315` checks including full `forestFieldMath()` set (high priority, core non-intersection, boulder obstacles/logs, slope sockets planting, `NW_NATURE_PLANT_03` wheat exclusion and 1-in -1 preservation of `scale`/single bush position) — **PASS**.
- `gothic-grass-test`: `23 020 660` check-up — **PASS**.
- `scripts/check.py run --all`: `forest/test_forest_flora_gen.py` (`4 passed`) — **PASS**.
- `engine-platform-link` (`25` objects, all `platform`), `engine-rpg-link` (`26` objects) `engine_layers.py check` (`0` new infringements), `debt.py check` (`0` growth of tech debt) — **PASS**.
- `scripts/island.sh` (slab-run `platform`) — **PASS**.
