# D6task 4: long-distance landscape tiles (4×4 piece = 256 m)

Date: 2026-12-05
Branch: `feat/landscape-d6-task4-far-tiles`
Related documents [`docs/landscape-plan.md`](../../../docs/landscape-plan.md) (line D6), [`reports/engine/2026-11-18-cluster-lod/README.md`](../2026-11-18-cluster-lod/README.md) (objection 4), [`reports/engine/2026-12-05-landscape-d4-collision/README.md`](../2026-12-05-landscape-d4-collision/README.md).

## Why you need it (original numbers)

In tasks 1–3 step D6 hierarchy of clusters is being built **inside each 64 m piece** and stored in `.wcb` v6. All edges of the open circuit 64 m piece are permanently fixed so that neighboring pieces can choose different levels without slits. From this follows three measured limits for the far ring `Far` (`~200–1000 м`):

1. ** GPU (`LandscapePages`) memory and CPU reading in the far ring grow linearly with density L0.**
   Even for a chunk in 400–900 m from the `LandscapeStreaming` (`Jivat/common/graphics/worldview.cpp`) camera reads the full `.wcb` v6 (L0 + all levels of the hierarchy), packs all the meslets pours L0 + rough levels into `LandscapePages` (and builds BLAS for L0 at `-rt 1`), creates a 10–25 rendering basket for each piece and holds the `.wcb` file in memory (`CookedChunkSource::setResident`).
   - The measurement of the 3 problem on `NEWWORLD`:
     - `×1` (403 piece, 473 502 triug. L0): Near `13,4 МБ`, all resident **`77,8 МБ`** chunks of useful GPU (L0 + graph).
     - `×4` (439 chunks, 1,89 million tregues. L0): Near `42,5 МБ`, all resident **`248,1 МБ`** pieces of useful bytes GPU.
   - Measurement D3 task 9–10 on `NEWWORLD g16` (`subdivide 2`, 463 piece, 7,57 million triuga. L0):
     - `.wcb` v6 on disk - **660 MB** (`147 МБ` sections of graph + `513 МБ` base).
     -  L0 of all 463 pieces – **725 MB** smacklets; with hierarchical levels, a complete far ring in flyby (`zFar = 1 км` covers almost the entire island of 1,4 × 1,4 km) inflates `LandscapePages` to **>1,3 GB VRAM** and generates hundreds of publications `Far`.
2. **The inner joints of 64 m pieces cut simplification and produce small meslets.**
   In the `4×4` grid, a piece (256 m × 256 m) of 40 ribs of the pieces **24 (60%) — internal**. When `4×4` pieces are combined into one long-range tiles, the internal boundaries of 64 m become normal internal manifold ribs and freely collapse.  16 of individual `.wcb` pieces is replaced by a **single-handed** compact object `Landscape` (~ in 10–16× less than publications and entries of baskets in the far ring).
3. **Screen error at the distance of the far ring subpixel.**
   With vertical FOV `67,5°` (`projection[1][1] = 1,496606`) and `2560×1440` resolution, the projection scale is equal to `0,5 × 1,496606 × 1440 = 1077,56 px`. At the distance of **`D ≥ 192 м`** (3 piece, just abroad `NearExitRadius = 3`):
   - mistake **`12 см`** grant **`0,67 px`** with 1440p (`0,50 px` with 1080p);
   - on the `D = 256 м` (4 piece) the same error — **`0,50 px`** with 1440p (`0,38 px` with 1080p).
   That is, simplification of `4×4` tile with a **`12–15 см`** tolerance (and strict **`1 см`** tolerance for water, alpha test and double-sided cards) visually irreversibly L0 outside the near detailed area (rule `AGENTS.md` from 2026-11-25Optimization should not be visible to the player).

## How others decide and what traps are there

- **Unreal Engine 5 World Partition HLOD (Instanced / Merged / Simplified Mesh + Proxy).** The grid cells are combined offline into larger tiles (256–512 m), the inner seams of the cells are opened to simplify the process. Switching occurs along the distance with hysteresis.
  - *Trap 1 - boundary cracks "long-range ↔ detail".* If the outer boundary of the tile is simplified freely, there are gaps and T-junctions with neighboring detailed pieces. Skirts (skirts) solve the gap partially, but pierce the slopes and give false shadows in the slit VSM.
  - * 2 Trap – Hole frame or Z-fighting transition.* If you unload a long tile before publishing all its detailed pieces, the hole blinks; if you show both at the same time, you have Z-fighting on the slopes.
  - * 3 Trap – Burning one satin per tile.* Baking top-down textures on 256 m breaks vertical cliffs, canopies and caves loses PBR normal /ORM/moisture/macro-tone (`landscape_blend.glsl`) and gives a visible color jump at the 200 boundary m.
- **Horizon / Frostbite / CDPR terrain proxy tiles.** Store pre-calculated long-range tiles with the preservation of materials (or with tiles engine materials), a rigid external boundary of the tiles under the L0and atomic substitution "of tile children" single-frame.
- ** float32 accuracy in `meshopt_simplifyWithAbsoluteAttributes` (our experience in D4).** At the coordinates of the whole world 1,4 km, the noise of the float32 quadrique exceeds 5 cm; in the local coordinates of the tiles 256 m (`±128 м` from the center of the tiles, shift to the local center before simplification!) the accuracy of float32 is `< 0,002 см`, which completely eliminates the rounding error.

## What our engine and tools can do (code audit)

- **`Jivat/common/worldchunkcookedsource.{h,cpp}` and `worldchunkcatalogue.{h,cpp}`:**
  - Keep it `CookedSet` (`index`, `indexSha256`, `source`, `cells`, `dir`, `overrideDir`).
  - `ChunkResidency` (`common/world/chunkresidency.{h,cpp}`) divides the cells into `Outside`, `Far` (`<= zFar`, output `zFar + 64 м`) and `Near` (`NearRadius = 2`, output `NearExitRadius = 3` according to Chebyshev).
- **`Jivat/common/physics/worldcollisionbundle.{h,cpp}` and `worldcollisionbuild.{h,cpp}` (D4):**
  - Ready-proven binary companion package template (`GWCO` v1, 144-byte header 16-byte section alignment, binding to `indexSha256` and `cloth-world.csv`, `BaseFormat.cmake` does not change).
  - Ready-made multithreaded builder on `meshoptimizer` with determinism (`-ffp-contract=off` / `/fp:precise`).
- **`Jivat/common/graphics/mesh/landscape.{h,cpp}` and `worldview.cpp` (`LandscapeStreaming`):**
  - `Landscape` accepts any `PackedMesh` (including `LandscapePages`, `texturePosition`, `LandscapeSeamField`, RT BLAS) and already has `setVisible(bool)`!
  - **Important detail from the audit (`landscape.cpp:54–65` + `landscape_blend.glsl:447–479`):** for the world-projected matching of rock/earth materials and macro-tone between detailed pieces and distant tiles at the far tiles  `material.landscapeMeta` must be displayed via `LandscapeSeamField` and `LandscapeSeamField` must be displayed supports extra-flow `extractRaw` + `addPrecomputedChunk`/`dropChunk` for synthetic `ChunkId`!
  - `LandscapeStreaming`  `worldview.cpp` has `MaxReadyPacks`, `Landscape packing` Workshop Pool, `2 мс` Publication Budget and Metrics `LoadProbe` (`[cluster-lod]`).
- **The gaps that we close:**
  1. No format and offline collector of long-distance tiles `4×4`.
  2. No `CookedChunkSource::evictHierarchy(cell)` to immediately release CPU bytes of `.wcb` when detailed chunks go under the long tiles.
  3. `LandscapeStreaming` always loads each `Far` piece individually, unable to replace the `4×4` group with one long-range tiles with an atomic transition without holes.

## Architecture and format

### 1. Binary package `fartiles.wft` (`GWFT` v1)

It is located next to `chunks.wci`, `cloth.wcl` and `collision.wcol` (`cookedFarTilesPath(dir, overrideDir, outDir)`). Not included in `BaseFormat.cmake` Existing bases remain valid without re-importation.

- **Header (144 byte, little-endian):**
  - `magic = "GWFT"`, `version = 1`, `byteOrder = 0x01020304`, `headerSize = 144`, `fileSize`
  - `worldSize` (u64), `worldCrc32` (u32), `cells` (u32)
  - `tileCells` (u32, default `4`), `flags` (u32), `clothAlgorithm` (u32)
  - `targetErrorCm` (f32), `maxErrorCm` (f32)
  - `indexSha256` (32 B), `rulesSha256` (32 B)
  - `sectionCount` (u32 = 6), `directoryOffset` (u64)
- **Sections (16-byte alignment):**
  1. `tiles` (`wft::Tile`, 64 B): `tileX, tileZ` (i32), `min[3], max[3]` (f32), `cellFirst, cellCount`, `vertexFirst, vertexCount`, `triangleFirst, triangleCount` (u32), `maxErrorCm` (f32), `reserved` (u32).
  2. `tileCells` (`uint32_t`): indexes of pieces in order `world.json`, each empty piece belongs to exactly one tile.
  3. `vertices` (`wft::Vertex`, 36)B: `x, y, z, nx, ny, nz, u, v` (f32), `light` (u32) – deduplicated wedge vertices.
  4. `triangles` (`wft::Triangle`, 16 B): `v0, v1, v2` (u32 locally in the tile), `material` (u32 in the section 5).
  5. `materials` (`wcb::Material`, 88 B) - format common to `.wcb`.
  6. `strings` (`uint8_t`) — UTF-8 lineage.
- **Reading in the game without keeping the file in RAM:** `FarTileBundle::openHeader(path)` checks the header, directory, tables `tiles`, `tileCells`, `materials` and `strings` (~50–100 KB in memory). The geometry of a particular tile is read from the disk offset on the background stream `Landscape packing` through the `readTileMesh(tileIndex)` flow-safe (with check of index boundaries) and packaged in the `PackedMesh`.

### 2. Offline collector (`common/worldfartilebuild.{h,cpp}`)

1. Reads the baked world (`readCookedWorld`) and cloth exclusions (`cloth.wcl`), discarding the triangles of the fabric (as in the game).
2. Groups unempty pieces into `4×4` tiles `floorDiv(cell.x, 4)`, `floorDiv(cell.z, 4)`.
3. Finds canonical vertices positions found in **piecewise off-tiles** (`outsideTileShared` – includes the entire outer boundary of 256 m and rare non-manifold interchance contacts).
4. Parallel to all tiles:
   - Unites triangles of all pieces of tile into one mesh (all 24 internal boundaries of 64 m become normal internal manifold ribs!).
   - Deduplicating wedges `(position, normal, uv, light, material)`.
   - Moves the coordinates to the local center of the tile (accuracy float32 `< 0,002 см`).
   - Calculating `vertex_lock`:
     - `Lock` for positions from `outsideTileShared` (the outer contour of 256 m tile is guaranteed bitwise to match the L0 of adjacent tiles and detailed 64 m pieces — **0 slits and 0 T joints**!);
     - `Lock` open edges, borders of bilateral sheets and non-manifold joints (`!EdgeIncidence::isInterior()`) – automatically protects the contours of rocks and foliage cards;
     - `Lock` for material break nodes and boundaries of different materials (or `meshopt_SimplifyVertex_Seam` along smooth attribute seams).
   - Simplifies two passes through `meshopt_simplifyWithAttributes` in local tile coordinates (weight of attributes as in D6:normal `50`, UV `25`colour `20` cm; `meshopt_SimplifyErrorAbsolute | meshopt_SimplifyPreserveFolds`,  `Sloppy` and `Regularize` free – `Regularize` `0,1 × длина ребра` fine blocked convolutions on the edges 5 m with a tolerance of 15 cm):
     - **Opaque landscape** (`lockedMaterial == 0`): `targetErrorCm = 15.0 см` (subpixel `D ≥ 192 м`!).
     - **Water, alpha test, bilateral and `dont_collapse`** (`lockedMaterial == 1`): `targetErrorCm = 1.0 см` (slams 16× flat `g16` back to ×1 s `< 0,1 см` error without changing the silhouette of the cards and the plane of the water!). Strictly collinear inner open tops (`dot < -0.9999`) are unlocked to collapse the broken edges.
   - Returns coordinates to world coordinates, discards degenerate triangles, collects compact tiles and records `fartiles.wft` atomically.
- CLI: `content-convert build-far-tiles <world dir> [--content <dir>] [--out <dir>] [--tile-cells 4] [--error-cm 15]`,  `verify-cooked-world` check, autoassembly in `stress-base` at `subdivide > 0` (disconnection flag `--no-far-tiles`).

### 3. Renttime integration (`common/graphics/landscapefartiles.{h,cpp}` + `worldview.cpp`)

- **Switches and rollbacks:**
  - `JIVAT_FAR_TILES=0` (or `[INTERNAL] farTiles=0`) turns off long-distance tiles.
  - `JIVAT_CLUSTER_LOD_PX=0` (L0 standard) turns off tiles always, even when clearly `JIVAT_FAR_TILES=1`. `JIVAT_CLUSTER_LOD=0` turns them off if `JIVAT_FAR_TILES` is not explicitly set in `1`.
  - Absent `fartiles.wft` - a quiet pullback to a biting `Far`; broken or outdated file, as well as baked set with a changed after baking GLB piece (`CookedSet::stale`, as in fabric and collision) - one line of `[world-far-tiles]` in the log and rollback.
- **Tile modes (hysteresis):**
  - `DetailEnterDist = 192 м` (3 piece), `DetailExitDist = 256 м` (4 piece) from 3D AABB tile to the nearest  `{hero, camera}` (and any tiles with at least one `Near` piece `Detail`).
  - `Outside`: tiles in `Outside`.
  - `FarTile`: not `Outside` or `Detail` (all pieces outside the near detailed zone, at least one in the `Far`).
- **Atomic exchange without holes and Z-fighting:**
  - `FarTile → Detail`: `tile.gpu` remains visible; detailed pieces are packed on the workmen and published **hidden** (`setVisible(false)`). Only when published (or dropped in a rollback) every piece of tiles not in `Outside` — `Near` and `Far`, including after teleport – in one step removed `tile.gpu` and all detailed pieces are called `setVisible(true)` (`farTileSwapReady`). While the tile is waiting, its `Far` pieces are packed and published with the priority of the near ring (`swapPriority`), rather than one per frame.
  - `Detail → FarTile`: detailed pieces remain visible while the workman packs `tile`. In the `tile.gpu` post frame, detailed tiles are immediately unloaded and invoke `CookedChunkSource::evictHierarchy(cell)` to release CPU bytes `.wcb`.
  - `LandscapeStreaming::ready()`  `pending` takes into account the availability of tiles and unfinished exchanges.

## Acceptance criteria

1. **Contracts CPU (`gothic-fartiles-contract`):**
   -  `GWFT` v1: round-trip, check all header/index/boundary/damage errors, rollback.
   - Simplification of `4×4` on dense synthetics (`g16`-equivalent): reduction of `> 4×` triangles, unlocking of internal seams 64 m **bit-matching** of all edges of the outer perimeter 256 m with L0 (0 slits and 0 T junctions) preservation of Material Boundaries and Alpha Card Test.
   -  `FarTile ↔ Detail ↔ Outside` state machine: no frame with a hole or simultaneous display of tiles and children, correct `pending == 0`, correct `JIVAT_FAR_TILES=0`.
2. **Measurements on Ryzen (RTX 3080, Vulkan `TEMPEST_OFFSCREEN=1`) on `NEWWORLD` ×1 and `g16`:**
   -  `fartiles.wft` assembly: time, file size, triangle/machelter compression.
   - `streaming-flythrough` and far panoramas (`JIVAT_FAR_TILES=0` vs `=1`):
     - The reduction of `live_geom_bytes`, `reserved_geom_bytes`, `live_meshlets` and the number of `Far` publications by `g16`.
     - No jumps in frame time during exchange `FarTile ↔ Detail`.
     - Visual matching of panoramas and flybys (comparison of frames `off | on`, `MAE` / absence of visible slits, holes and jumps of color).
3. **gameplay immutability:** 24- `npc-day-parity` on `dev-ubuntu` - a bit match.
4. **Security checks of the repository:** `BaseFormat.cmake` untouched, `scripts/check.py run`, `scripts/engine_layers.py`, `scripts/debt.py check --base origin/main`, `scripts/commit_identity.py check`, `scripts/large_files.py check`.

## Results

Tested 2026-12-05 on Ryzen (AMD Ryzen 9 3950X, RTX 3080 10 GB Vulkan `TEMPEST_OFFSCREEN=1`, GCC 15.2 `RelWithDebInfo`, `-Wall -Wconversion -Werror`) and `dev-ubuntu` (24gameplay parity).

### 1. Build and CPU Contracts

- Gathered without warning: `Gothic2Notr`, `content-convert`, `gothic-fartiles-contract`, `gothic-wcb-contract`, `gothic-wcb-source-contract`, `gothic-world-catalogue-contract`.
- Checking the boundaries of the `engine-platform-link`, `engine-rpg-link` (29 objects) and ZenKit include guard (601 TU) passed.
- `gothic-fartiles-contract`: **OK** (determinism, reduction of `> 4×` on the synthetic `8×4` pieces, unlocking of the internal seams 64 m, bitwise matching of the outer perimeter 256 m with L0, saving alpha test cards, `PackedMesh`, parity `openHeader` + flow-safe `readTileMesh`, `CookedSet` failures and spoilage, hysteresis and switches).
- `gothic-wcb-contract`, `gothic-wcb-source-contract`, synthetic `gothic-world-catalogue-contract`: **PASS**.

### 2. Offline `fartiles.wft` build and `verify-cooked-world`

| Peace | Tiles (pieces) | Treug. L0 → FarTile | Compression | Size `fartiles.wft` | `max_err` | Assembly time | `verify-cooked-world` |
|---|---:|---:|---:|---:|---:|---:|---|
| `NEWWORLD ×1` | 37 (403) | 472 222 → 423 444 | ×1,12 | 31,1 MB (29,7 MiB) | 14,991 cm | 0,41 s | PASS (3,2 s) |
| `NEWWORLD g16` | 43 (463) | 7 556 000 → 2 110 378 | **×3,58** | 97,8 MB (93,2 MiB) | 14,996 cm | 6,05 s | PASS (55,1 s) |
| `ADDONWORLD g16` | — | 5 310 208 → 646 904 | **×8,21** | 35,6 MB | ≤ 15 cm | 4,71 s | PASS |
| `DRAGONISLAND g16` | — | 1 468 000 → 185 259 | **×7,92** | 9,5 MB | ≤ 15 cm | 2,18 s | PASS |
| `OLDWORLD g16` | — | 1 407 408 → 191 096 | **×7,37** | 11,1 MB | ≤ 15 cm | 0,81 s | PASS |

Note on `NEWWORLD g16`: opaque landscape shrinks to approximately **15×** before the density of `×1` (e.g `BARK_04` `0,96×`, `STEIN_03` `1,12×`, `WALDBODEN_03` `1,15×` from `×1`); the `2,11M` remnant is mainly made up of the original 2002 crown shells (`NW_NATURE_TREE*`)—crossing non-manifold bilateral stars (6–16 edges) fixed to `1 см` under the alpha D coating rule6.

### 3. Profiled flyby `streaming-flythrough` (Ryzen RTX 3080, 1280×720, `FRAME_PROFILE=ON`, `APP_CADENCE=ON`, `LOADPROBE=1`, `-nointro`)

#### `NEWWORLD g16` (`JIVAT_FAR_TILES=0` → `=1`)

| Metric | `FAR_TILES=0` (biting Far) | `FAR_TILES=1` (long-tiles 4×4) | The effect |
|---|---:|---:|---:|
| Complete GPU memory of the process (`run` / `fly`) | 3 567,9 / 3 567,9 MiB | **2 684,3 / 2 813,7 MiB** | **−883,6 / −754,2 MiB (−24,8% / −21,1%)** |
| `LandscapePages` used (`live_geom_bytes`) | 749,1 MB (785,5 MB) | **443,5 MiB** (416,5–469,4 MB) | **−305,6 MiB (−40,8%)** |
| `LandscapePages` reserved / page | 755,4 MIB (52 p.m.) | **471,3–509,1 MIB (33–35 p.m.)** | **−32,6% … −37,6%** |
| Living smuglets (`live_meshlets`) | 236 017 | **125 157 – 141 050** | **−40,2% … −47,0%** |
| Meshlets of the far ring (351–383 pieces) | ~176 000 | **13 594 – 16 398** (36–38 tiles) | **×11–13 less** |
| `level_buffer_bytes` (cluster LOD) | 12,44 MB | **7,48 MB** | **−39,8%** |
|  `Far` Publications Before the Route Begins | 420 | **107** | **×3,9 less** |
| Dynamic exchanges `FarTile ↔ Detail` (`run` / `fly`) | 0 | 51 / 50 (`p50 = 0,46 мс`, **`p99 = 2,38 мс`**, `max = 2,47 мс`) | leap-free |
| Frame `run` p50 / p99 | 5,003 / 5,896 ms | **5,016 / 5,892 ms** | `< 8,33 мс` (120 FPS) |
| Frame `fly` p50 / p99 | 5,021 / 6,257 ms | **5,010 / 7,453 ms** | `< 8,33 мс` (120 FPS) |

#### `NEWWORLD ×1` (`JIVAT_FAR_TILES=0` → `=1`)

| Metric | `FAR_TILES=0` | `FAR_TILES=1` | The effect |
|---|---:|---:|---:|
| `LandscapePages` used (`live_geom_bytes`) | 65,5 MIB (6 p.m.) | **51,7 MIB (5 p.m.)** | **−21,2%** |
| Living smuglets (`live_meshlets`) | 20 649 | **15 795 – 16 398** (`tile_meshlets = 4 906 – 5 551`, 29–31 tile) | **−20,6% … −23,5%** |
| `level_buffer_bytes` | 1,25 MB | **0,84 MB** | **−32,5%** |
|  `Far` Publications Before the Route Begins | 360 | **116** | **×3,1 less** |
| Exchanges `FarTile ↔ Detail` | 0 | `p99 = 1,96 мс` | leap-free |
| Frame `run` / `fly` p99 | 5,904 / 5,910 ms | **5,951 / 7,580 ms** | `< 8,33 мс` |

### 4. Visual reconciliation `streaming-shots` (RTX 3080 Vulkan `1280×720`, `FAR_TILES=0` vs `=1`)

| Point of view | `NEWWORLD g16` (`MAE` / `px>5` or `px>20`) | `NEWWORLD ×1` (`MAE` / max) |
|---|---|---|
| `perf-market` | `0,000 / 255` (`px>5 = 0,00%`) | `0,000 / 255` |
| `perf-harbour` | `0,001 / 255` (`px>5 = 0,00%`) | `0,001 / 255` |
| `perf-forest` | `0,001 / 255` (`px>5 = 0,00%`) | `0,000 / 255` (`max = 0,0`) |
| `perf-market-teleport` | `0,339 / 255` (`px>5 = 0,00%`, `max = 5,0`) — zero-frame | `0,009 / 255` (`max = 3,0`) |
| `perf-island` (panorama 300–800 m) | `0,667 / 255` (`px>20 = 0,76%`) — visually checked, without gaps, holes and jumps of color | `0,020 / 255` (`px>20 = 0,01%`) |

 `streaming-shots` `g16` peak `page_used_bytes` drops from `749,1` to `504,0 МиБ` (`−32,7%`,  `perf-market` `749,1 → 410,1 МиБ`, `−45,3%`), `52 → 37` pages, publications `463 → 242` (`−47,7%`).

### 5. Gameplay parity (`dev-ubuntu`)

- `BENCH_HOST=dev-ubuntu bash scripts/bench.sh npc-day-parity`: **PASS** (`exit 0`, 202 s, exact battle counters `12869 / 1267 / 2`).

### 6. Audit corrections Codex (#2055)

 Codex revue comes after merz #2055. All three comments were confirmed by code and corrected by the following PR:

- **P1, squash.** The tile was removed as soon as its `Near` pieces were ready, and immediately at the teleport, although `Far` pieces of the same tile were still packed and published one per frame. Now the tile only leaves when each piece is finished not in `Outside` (`farTileSwapReady`, contract `testSwapWaitsForEveryCell`). Expectant `Far` pieces go with near-ring priority.
- **P1, modified GLB piece.** `checkFarTileBundle` I didn't look at `CookedSet::stale`: after editing GLB with the same results of the mesh, the old tiles would show geometry in the distance before editing. This is a set that is rejected as in `cloth.wcl` and `collision.wcol`.
- **P2, standard L0.** A clear `JIVAT_FAR_TILES=1` bypassed the defense `JIVAT_CLUSTER_LOD_PX=0`. Threshold check now goes first; contract.

### 7. Integration into `cook-world` and `world_cook.py` (2026-12-06)

- `content-convert cook-world`  `fartiles.wft` is automatically collected after `cookWorldChunks` ( `--no-far-tiles`),  `content-convert stress-base` builds it on any `subdivide` (including `×1`, shuts down `--no-far-tiles`). `verify-cooked-world`  `fartiles.wft` is tested with `.wcb` and `cloth.wcl`.
- `scripts/content/world/world_cook.py` (`world_edit.py build` / `build-region` / `cook`) publishes `fartiles.wft` atomically before the `chunks.wci` write, skips the record when the bytes match, and deletes the file without a converter or when cleaning the set.  `test_world_edit.py` tested (including real `cook-world` + `verify-cooked-world` on the `NEWWORLD`).
- Broken cross-platform determinism ARM64 (`AppleClang`) ↔ x86-64 (`GCC 15.2`): `NEWWORLD ×1` (`31 102 872` bytes 37 tiles) and `NEWWORLD g16` (`97 766 616` bytes, 43 tiles `2 110 378` triug., `max_err 14,996 см`) matched to byte.

### 8. Measurement of Metal by Mac (Apple M1 Pro, 16-core GPU, Metal 4, `1280×720` / Retina `2560×1440`, 2026-12-06)

#### `NEWWORLD g16` (`streaming-flythrough`, `FAR_TILES=0` → `=1`)

| Metric (Metal, Apple M1 Pro) | `FAR_TILES=0` | `FAR_TILES=1` | The effect |
|---|---:|---:|---:|
| `LandscapePages` used (`live_geom_bytes`) | 576,2 MiB | **305,6 – 347,1 MiB** | **−39,8% … −47,0%** |
| `LandscapePages` reserved / page | 581,1 MIB (52 p.m.) | **352,6 – 391,7 MIB (32–35 p.m.)** | **−32,6% … −39,3%** |
| GPU working set (`tex_device_usage_bytes`, `run`/`fly`) | 1 245,4 / 1 245,5 MiB | **1 015,6 / 1 052,9 MiB** | **−229,8 / −192,6 MiB** |
| Living smuglets (`live_meshlets`) | 236 017 | **125 160 – 141 053** (`tile_meshlets = 13 595 – 16 401`) | **−40,2% … −47,0%** |
| `level_buffer_bytes` | 12,46 MB | **7,36 MB** | **−40,9%** |
| Exchanges `FarTile ↔ Detail` (`run` / `fly`) | 0 | 51 / 50 (`p50 = 0,36 / 0,23 мс`, `p99 = 5,22 / 2,13 мс`) | holeless |
| Frame `appcadence` p50 / p95 / p99 | 15,01 / 16,77 / 21,10 ms (69,6 FPS) | **14,36 / 18,21 / 24,94 ms (68,2 FPS)** | control-level |

On **`NEWWORLD ×1` (Metal):** `LandscapePages` used `50,4 → 38,6–40,6 МиБ` (`−19,4% … −23,4%`),  `6 → 5`, `live_meshlets` `20 649 → 15 791–16 428`, `level_buffer_bytes` `1,28 → 0,87 МБ` (`−32,0%`), `appcadence` p50 `16,67 → 13,36 мс` (`59,1 → 74,5 FPS`), exchanges `p99 = 1,21 / 1,38 мс`.

#### Deterministic `streaming-shots` and Species Acceptance (`g16` Metal)

- `perf-market` `MAE = 0,000/255`, `perf-harbour` `0,000/255` (`max = 0,0`), `perf-forest` `0,000/255` (`max = 0,0`), `perf-island` (panorama 300–800 m) **`MAE = 0,008/255`** (`px>20 = 0,00%`), `perf-market-teleport` (frame immediately after teleport for 200 km without `streaming wait`) **`MAE = 0,000/255`** (0 holes).
- **User acceptance (2026-12-06):** pairs of panoramas (`perf-island-det-pair.png`, `perf-market-teleport-det-pair.png`, `pano-far-pair.png`, `pano-near-pair.png`) and glued flyby clips (`fly-pullback-pair.mp4`, `fly-route-pair.mp4`) in `~/.local/share/gothic-ai/d6-far-tiles-mac/accept/`.

### 9.  MSVC x64 (`ryzen-win`) and independent island check (2026-12-06)

- **`ryzen-win` (Windows 11 x64, MSVC 19.50 / Ninja, RTX 3080 Vulkan):** all affected files (`worldfartilebundle.cpp`, `worldfartilebuild.cpp`, `landscapefartiles.cpp`, `worldview.cpp`, `worldcook.cpp`, `stressbase.cpp`), `engine-platform-link.exe`, `engine-island.exe` (28 objects verified, including `worldfartilebundle.cpp.obj`) and `gothic-fartiles-contract.exe` built error-free; `gothic-fartiles-contract.exe` — **OK**; `engine-island.exe` run on RTX 3080 Vulkan (521 frame median 2 ms, p95 2 ms; stop to `shot` due to Session 0 without interactive desktop). On `main`, three third-party regressions were also detected during the MSVC assembly (`Tempest/Engine/ui/dialog.h`, `common/society/combat.h:86`, `common/testbench_society_export.cpp:313` - not related to this task).
- **MacBook (`AppleClang` ARM64):** `gothic-island-program-test` — **PASS** (`835` checks `passed: true`), `engine-island` and `engine-platform-link` — 28/29 facilities checked `engine_layers.py` and ZenKit guard (605 TU) — PASS.
