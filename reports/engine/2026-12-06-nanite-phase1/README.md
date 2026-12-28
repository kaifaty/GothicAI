#  1: The Foundation of Memory and Scale Nanite

Date: 2026-12-06
Plan: [`docs/nanite-geometry-plan.md`](../../../docs/nanite-geometry-plan.md)
Base: [`reports/engine/2026-12-06-nanite-phase0/README.md`](../2026-12-06-nanite-phase0/README.md) (PR #2086)

- **Objective of (the game architectural):** 120 FPS (`8,33 мс` full frame) with 1 000 000 individual NPC, `0` visible simplifications, `100 %` bit parity simulation.
- **Subsystem budgets of the Phase 1 (RTX 3080, `2560×1440`, Vulkan):** `RT Proxy BLAS ≤ 96 МиБ`, compression of geometry `≥ 4×`, `ClusterPagePool 256–512 МиБ` with 0 OOM/hole, GPU `Cluster BVH ≤ 0,35 мс` p99.

---

## Step 1.1 — RT Fallback Proxy BLAS

### Implementation
1. **Deterministic waterproof proxy cut selection (`ClusterLod::selectProxyCut`):**
   - Added to [`Jivat/common/graphics/mesh/clusterlod.h`](../../../Jivat/common/graphics/mesh/clusterlod.h) and [`clusterlod.cpp`](../../../Jivat/common/graphics/mesh/clusterlod.cpp).
   - Looking for a minimum error threshold `T` monotonous `Group::errorCm` (binary search `targetRatio = 5 %`, `minErrorCm = 8 см`, `maxErrorCm = +∞` to achieve the upper valid slice of DAG, `minTriangles = 128`), keeping all open boundaries, the continuity of materials seams and blocked tissue/alpha test groups (`blockedGroups`).
   - Why `maxErrorCm = +∞`: In `.wcb` v6 landscape (`0_0.wcb` on `g16`) `Group::errorCm` includes the color weights of the tops and UV seams (`медиана = 410,5 см`), so the `64 см` threshold left the `89,4 %` triangles while the upper valid cut of DAG (where `ClusterLod::build` already strictly guarantees boundaries and contours) reduces the `180 773 → 25 657` trige. (`7,05×`).
2. **4-basket-side layout without duplication of buffers (`PackedMesh`):**
   - In [`packedmesh.h`](../../../Jivat/common/graphics/mesh/submesh/packedmesh.h) and [`packedmesh.cpp`](../../../Jivat/common/graphics/mesh/submesh/packedmesh.cpp), the clusters of each submixture are arranged in order `[L0 && !proxy] [L0 && proxy] [!L0 && proxy] [!L0 && !proxy]`.
   - And the prefix L0 (`[iboOffset, +clusterL0Length)` for `TexelDensity`, `LandscapeSeamField` and `JIVAT_RT_PROXY_BLAS=0`), and the proxy slice (`[rtProxyOffset, +rtProxyLength)`) remain strictly adjacent without a single extra byte VBO/IBO.
   - Connected to [`staticmesh.cpp`](../../../Jivat/common/graphics/mesh/submesh/staticmesh.cpp) and [`landscape.cpp`](../../../Jivat/common/graphics/mesh/landscape.cpp) under the [`rtproxyblas.h`](../../../Jivat/common/graphics/rtproxyblas.h) (`JIVAT_RT_PROXY_BLAS=0|1`, `[INTERNAL] rtProxyBlas=0|1`, default `1`; automatically shuts down when `JIVAT_CLUSTER_LOD_PX=0` is not explicitly specified `=1`).
3. **Correction of `chunkOverrideDir` in the [`worldbase.cpp`](../../../Jivat/common/worldbase.cpp):**
   - For any non-empty `JIVAT_CONTENT` without landscape editing (e.g. `empty-content` or vob-only content `content-highpoly-clod`) `Resources::worldOverrideDir` returned a non-existent `<content>/worlds/NEWWORLD`,  `cookedIndexPath` silently disables `chunks.wci`, `.wcb` v6, `fartiles.wft`, and `collision.wcol`.  `chunkOverrideDir` is now only transmitted if you have `chunks.wci` or overdefined chunk files.

### Measurements (`ryzen-win`, RTX 3080, `2560×1440` Vulkan)

| Scenario | Variant | `RtScene BLAS` (total / `land` / `.clod`) | `RT tris` peak | `nvidia-smi` peak | `GI` (mean / p95) | `GPU total` (mean / p95 / p99) |
|---|---|---:|---:|---:|---:|---:|
| `highpoly-84m` (`.clod`) | Phase 0 (`proxy=0`, L0) | `539,9` / `59,1` / `480,8` MiB | `89,70M` | `5 847` MiB | `1,302 / 1,934` ms | `14,109 / 15,531 / 15,768` ms |
| `highpoly-84m` (`.clod`) | **Step 1.1 (`proxy=1`)** | **`86,7`** / `55,3` / **`31,4`** MiB (**`6,23×`** / **`15,3×`**) | **`8,93M`** (**`10,0×`**) | **`5 404` MiB (`−443`)** | `1,314 / 1,953` ms | `14,093 / 15,670 / 15,898` ms |
| `g16` (`streaming-flythrough`) |  0 (stitched, without `.wcb`) | `596,4` / `502,6` / — MiB | `41,50M` | `4 855` MiB | `2,028 / 2,966` ms | `8,332 / 10,338 / 13,283` ms |
| `g16` (`streaming-flythrough`) | Cooked `.wcb` + `fartiles`, `proxy=0` | `433,1` / `350,1` / — MiB | `39,07M` | `4 887` MiB | `1,940 / 2,851` ms | `7,938 / 9,886 / 12,861` ms |
| `g16` (`streaming-flythrough`) | **Cooked `.wcb` + `fartiles`, `proxy=1`** | **`274,6`** / **`188,3`** / — MiB (**`2,17×`** phase 0) | `36,69M` | **`4 639` MiB (`−248`)** | **`1,875 / 2,641` ms** (`−0,21` p95) | **`7,925 / 9,872 / 12,900`** ms |

###  GI quality check and reflections (`streaming-shots.bench`, `g16` `proxy=0` vs `proxy=1`)

| Racource (`2560×1440`) | `MAE` (/255) | `p99` (/255) | Signal brightness bias | pixels `> 10/255` |
|---|---:|---:|---:|---:|
| `perf-market.png` | **`0,1751`** | `1,00` | `+0,0115` | `0,001 %` |
| `perf-harbour.png` | **`0,3459`** | `3,00` | `+0,0262` | `0,000 %` |
| `perf-island.png` | `0,6894` | `11,00` | — | — |
| `perf-market-teleport.png` | `0,8148` | `2,00` | — | — |
| `perf-forest.png` | `2,9246` | `44,00` | `−2,0791` (darker, leaky) | `4,396 %` (cloud shadow shifting/leaf shifting `wait 10000`) |

### Checking Step 1.1
- **Mac (AppleClang ARM64):** `gothic-cluster-lod-test` (including `checkProxyCut`: waterproof, `≥ 5×` compression on the 64×64 grid, determinism, `blockedGroups`, 4 basket invariant switch), `gothic-wcb-contract`, `gothic-wcb-source-contract`, `gothic-worldbase-contract`, `gothic-mesh-impostor-test` (`46/46`), `gothic-fartiles-contract`, `gothic-island-content-test` (`42 588` Metal), `gothic-island-program-test` (`835` ), `scripts/engine_layers.py`, `scripts/debt.py check`, `scripts/check.py plan/run`.
- **Windows (`ryzen-win`, MSVC x64):**  `Gothic2Notr.exe` + `gothic-cluster-lod-test.exe` assembly (including `engine-platform-link` and `engine-rpg-link`), everything 1440p run-off `exit=0`.
- **Linux (`dev-ubuntu`, GCC x64):**  `npc-day-parity` (`exit=0`) — `npc-day.csv` and `npc-day-events.csv` are bitwise identical to the benchmark (`cmp` exit 0).
- **Local artifacts outside (git):** `.bench-out/nanite-phase1-1/`, `.bench/npc-day-parity-20261206-213342/`.

---

##  1.2 step – 64 KB compressed cluster pages and offline 4-articular BVH

### Implementation
1. **Deterministic [`clusterpages.h`](../../../Jivat/common/graphics/mesh/clusterpages.h) / [`clusterpages.cpp`](../../../Jivat/common/graphics/mesh/clusterpages.cpp) module in `gothic-cluster-lod` (`-ffp-contract=off` / `/fp:precise`):**
   - **Global Integer Position Grid without Cracks:** exact binary step `DefaultWorldPositionStep = 1/8 см` (`maxErr ≤ 0,625 мм`, common to all chunks of the world - the joints of neighboring chunks are quantized bitwise identically) and adaptive binary step of the object (`MinObjectPositionStep = 1/64 см`, ~14 bit by size of the mesh). Decoding `float(qOrigin + delta) * positionStep` in `int32` ensures bitwise matching of common vertices between neighboring clusters and chunks.
   - **Compact attributes and O(1) decoding GPU (`std430`):**
     - `oct8x2` normals (`16 бит`, max. error `< 0,85°`), adaptive quantized UV (`MinUvStep = 1/1024`, ≤ 10 bit / axis) lossless delta packing of RGBA8 colors (0 bit at constant color `ClusterFlagGreyRgb` 1 channel for gray baked light `.wcb`), sweep-line sorting of local vertices along the main axis of the cluster + cyclic mod-64 turn of triangles (saves bypass, O(1) access `6 + 2·idxDeltaBits` bit/triangle.).
   - ** `≤ 64 КБ` (`Root` + `Streaming`) and dependencies DAG:** terminal clusters are placed in `Root` pages; children of each non-terminal group (`parentGroup`) are atomically placed in one `Streaming` page, with `groupChildPage[]` and ancestral dependency lists preserved `pageDeps[]` (Guarantees 0 holes, 0 double renders and 0 cracks in any partial prefix streaming and LRU displacement).
   - **4- BVH (`BvhNode` 192 B, `BvhChild` 48 B, `std430`):** leveled LOD spatial subtrees with conservative `lodBounds`, `minOwnErrorCm`, `maxParentErrorCm` function `selectCutBvh` (a bit-by-bit match with `ClusterLod::selectCut`).
2. ** `.clod` v3 and `.wcb` v7 formats with full backward compatibility:**
   - [`.clod` v3 (`meshclusterlod.{h,cpp}`)](../../../Jivat/common/meshclusterlod.cpp): 64-byte header + compressed pages and 4-ar BVH + `readPaged()`; reading of old `.clod` v2 saved in full, validator updated [`scripts/content/building_set.py`](../../../scripts/content/building_set.py).
   - [`.wcb` v7 (`worldchunkbinary.{h,cpp}`, `worldchunkcook.cpp`)](../../../Jivat/common/worldchunkbinary.cpp):  13 (`bvh nodes`), 14 (`page headers`), 15 (`page data`,  `pageBlobFileOffset()` offset for direct page reading);  `.wcb` v2–v6 reading (including the complete v6 hierarchy without overbaking) saved.
   -  [`Jivat/CMakeLists.txt`](../../../Jivat/CMakeLists.txt) Adjustment: `JIVAT_ENABLE_FRAME_PROFILE=ON` on Windows `TEMPEST_BUILD_SHARED` is disabled  `Tempest` is linked to `FrameProfile` without LNK2019.

### Measurement and Verification of Step 1.2

| Metrics/checking | Result |
|---|---|
| Compression of geometry to GPU buffers `PackedMesh` (hill 72×72, `.wcb` / `.clod`) | **`4,04×`** (`812 → 201 КБ`) / **`4,36×`** (`810 → 186 КБ`) — above-threshold `≥ 4×` |
| 56 highly polygonal `.clod` (`highpoly-84m`, 7M unique. trio., `ryzen-win`) | v2 `210,56 МиБ` → **v3 `111,05 МиБ`** (`1,90×` to v2 on disk, **`~5×`** to GPU VBO+IBO); converting time of **`49,0 с`** (`0,87 с/тайл`, `0` errors) |
| `NEWWORLD` 403 chanca (`473 502` triugue., Mac ARM64 `cook-world` → `.wcb` v7) | Conversion **`2,4 с`** (`3,06 с` with fabric and `fartiles`), `verify-cooked-world` PASS (`2,5 с`) |
| Bitwise determinism ARM64 (AppleClang) == x86-64 (MSVC `ryzen-win`) | **`0xdd9f85bc5ab1d0c3 == 0xdd9f85bc5ab1d0c3`** (100 % coincidence) |
| Slits at the junctions of clusters and neighboring chanks (`gothic-cluster-lod-test`) | **0**  **16/16** is broken by matching ribs at the junction of two independently quantized chunks |
|  4-ar BVH (`selectCutBvh == selectCut`) parity and partial streaming | Bitwise matching across all 24 angles/thresholds; 0 cracks/holes/double renderings at each step of prefix streaming phazzing |
| Contracts Mac & Windows + Python | `gothic-cluster-lod-test` (ARM64 + x64), `gothic-wcb-contract` (403 chunka + v6 rollback), `gothic-wcb-source-contract`, `gothic-mesh-impostor-test` (`46/46` + v2/v3 `.clod`), `gothic-island-content-test` (`42 588`), `gothic-island-program-test` (`835`), `engine-{platform,rpg}-link`, `scripts/check.py run` (`56/56`) |

---

##  1.3 — GPU `ClusterPagePool` and asynchronous LRU streaming

### Implementation
1. **Core LRU and DAG prefix (`ClusterPageLru`) + Rentime [`clusterpagepool.h`](../../../Jivat/common/graphics/clusterpagepool.h) / [`clusterpagepool.cpp`](../../../Jivat/common/graphics/clusterpagepool.cpp):**
   - Strict ceiling slots (`JIVAT_CLUSTER_POOL_MB` / `[INTERNAL] clusterPoolMb`, default `384 МиБ`, `64 КБ` per slot stepwise growth from `32 МиБ` to)budget, fixed `Root` pages (not replaced)  DAG (`depsResident`, `residentChildCount`, prohibition of displacement of its own dependencies during installation) and fence-safe sheet LRU-suppression (`lastUsedFrame + FramesInFlight < frame`).
   -  `JIVAT_CLUSTER_STREAMING=0|1` / `[INTERNAL] clusterStreaming=0|1` (switch by default `1`).
   - Metadata + `Root` pages only from disk (`MeshClusterLod::readPagedMetadata` to [`meshclusterlod.{h,cpp}`](../../../Jivat/common/meshclusterlod.cpp)): no `Streaming` page loads into the disk at the start CPU RAM;  `RtScene` BLAS and `bbox` build lightweight `PackedMesh` proxy only from `Root` pages.
   -  `ioThread_` background stream reads the `Streaming` pages requested from the disk over the `pageBlobFileOffset + ph.blobOffset` bias, validates each page via `ClusterPages::validatePageBytes` and transmits to `prepareFrame` (no more than `32` streaming pages per frame via `cluster_page_upload.comp`, zero synchronous stops; reading GPU feedback via `BufferHeap::Readback` ring with lag `FramesInFlight = 3`).
2. **A single GPU decoder and culling of all passes (`V_HiZ`, `V_Main`, `V_Shadow0/1`, `V_Vsm`):**
   -  `meshletId = 0x80000000u | (poolSlot << 10) | localCluster` bit packaging and `L_ClusterPagePool = 30` ([`materials_common.glsl`](../../../Jivat/shader/materials/materials_common.glsl), [`cluster_page_decode.glsl`](../../../Jivat/shader/materials/cluster_page_decode.glsl), [`main.vert`](../../../Jivat/shader/materials/main.vert)) work without new shader permutations and is the same for Vulkan Mesh Shaders and Mac Metal Vertex Shaders.
   - [`cluster_page_cull.comp`](../../../Jivat/shader/materials/cluster_page_cull.comp) ( `cluster_page_cull`, `cluster_page_cull_hiz` variants with exact `packHiZ` / `hiZTileSize`, `cluster_page_cull_vsm`) estimates a cut of LOD, notes hot pages and priority screen error in `pagePriority[]`, seamlessly rolls back on resident ancestor with unprepared child (`0` holes, `0` cracks) and feeds the same cut into `V_Vsm` and shadow cascades (excluding `vsmPairCap` overflow and self-shading from rough proxy).

### Measurements (`ryzen-win`, RTX 3080, `2560×1440` Vulkan, `highpoly-nanite.bench` 84M+ trio.)

| Variant (`.clod` v3, `proxy=1`) | `nvidia-smi` peak / mean | CPU RAM (`working set` / `private`) | Residently in the bullet | Downloads/expulsion | `AppCadence` p50 / p99 / max | `view-1` GPU / `Vis` p99 | `view-2` GPU / `Vis` p99 | `view-3` GPU / `Vis` p99 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `STREAMING=0` (full VBO/IBO) | `5 356 / 4 579` MiB | `3 048 / 6 416` MiB | — | — | `14,41 / 20,74 / 87,33` ms | `12,07` / `0,887` ms | `14,90` / `0,897` ms | `15,31` / `0,921` ms |
| **`STREAMING=1`, `POOL_MB=384`** | **`4 387 / 3 916` MiB (`−969`)** | **`1 807 / 4 294` MiB (`−1 241 / −2 122`)** | `1 424` strap. (`89 MiB`, cap `128 MiB`) | `1 424` / `0` | `15,65 / 23,84 / 87,31` ms | **`9,97` / `0,306` ms** | `16,89` / `0,458` ms | `15,94` / `0,467` ms |
| **`STREAMING=1`, `POOL_MB=32` (LRU-stress)** | **`4 354 / 3 911` MiB (`−1 002`)** | **`1 823 / 4 236` MiB (`−1 225 / −2 180`)** | `512 / 512` p. (**`32 MiB`** rigid limit) | **`1 654` / `1 142`** | `14,54 / 21,76 / 89,91` ms | **`10,17` / `0,311` ms** | `15,36` / `0,342` ms | `16,32` / `0,350` ms |

- **Outcome to Phase 0 (`5 847 МиБ` VRAM):** the total savings of 1.1–1.3 steps were **`−1 460 МиБ` VRAM** (`5 847 → 4 387 МиБ`) and **`−2 122 МиБ` virtual-memory CPU** (`6 416 → 4 294 МиБ`) at `0` OOM, `0` holes/cracks and no peaks `AppCadence` (`87,31` vs `87,33 мс`).
- **Visual control (paired 1440p staff `highpoly-shots.bench`):** `pool32` (with 301–1142 live LRU displacements) vs `pool384` — `MAE = 0,95/255` (`p95 = 4/255`), `0` holes and slits; the VSM transfer to the pool slice eliminated the `vsmPairCap` (`524 288`) overflow, which caused `STREAMING=0` to lose 12 high polygon cliffs and walls (which explains the growth of `VSM-rendering` `0,87 → 4,15 мс` - shadows are really eroded, their caching closes in the Phase 3.3).
- **Motivation Step 1.4:**  `pool384` (`17 088` resident `PageTask`) time `Visibility` p99  `0,458–0,467 мс` (versus `0,342–0,350 мс` for `6 144` problems in `pool32`), what is directly removed by the hierarchical GPU BVH bypass in the 1.4 (`≤ 0,35 мс` p99 regardless of the number of pages).

### Checking Step 1.3
- **Mac (AppleClang ARM64 + Apple M1 Pro Metal):** `gothic-cluster-lod-test` (including 600-frame stress `checkClusterPageLru`: `installs=124, evictions=125`, hard limit, root-pinning, DAG-prefix, fence)-lag `gothic-mesh-impostor-test --gpu` (**61/61** – live rendering of streaming `.clod` v3 on Metal with disk download + switch to imposter), `gothic-wcb-contract`, `gothic-island-content-test` (`42 588`), `gothic-island-program-test`, `engine-{platform,rpg}-link`, `scripts/engine_layers.py`, `scripts/debt.py check`, `scripts/check.py run` (`12/12`).
- **Windows (`ryzen-win`, RTX 3080, MSVC x64):** `gothic-cluster-lod-test.exe` (ARM64 == x64), `highpoly-nanite.bench` (`pool384`, `pool32`, `stream0`), `highpoly-shots.bench` (visualization), `NEWWORLD g16` (`streaming-flythrough.bench`, `oom=False`, `exit=0`).

---

## Step 1.4 — 2 pass Indirect GPU Cluster BVH Traversal

**Goal:** replace the flat linear circumvention `pageTasks[]` (`cluster_page_cull.comp`) with hierarchical bypass of 4-ar BVH on GPU (`JIVAT_CLUSTER_BVH=1` / `[INTERNAL] clusterBvh=1`,  `=0` rollback to 1.3 step) with all SM, cut off by `maxParentErrorCm` / frustum / Hi-Z / VSM and bit parity cut with CPU oracles.

### Architecture and key modules

- **Two-pass indirect pipeline (removes load imbalance 1 workgroup/instant and `O(clusters × 300 VSM pages)`):**
  - `Jivat/shader/materials/cluster_bvh_common.glsl` — generalization `PagedInstance`, `BvhNode`/`BvhChild`, `VsmCutCluster`, `pagedProjectError`, `pagedClipsFar`, `mergeBoundingSpheres`.
  - `Jivat/shader/materials/cluster_bvh_traverse.comp` (`base`, `-DHIZ`, `-DVSM`) — **Passage 1**: 1 workgroup (`64` of = `16` stream BVH × `4` of the child) on active `PagedInstance`,  `4 KiB` shared memory local stack without global spinlocks (1 node/step in `sp >= 256` eliminates overflow,)bypassing only BVH (0 readings `pageWords[]`), recording of surviving resident leaves in `bvhLeavesGpu_` + lock-free update `bvhIndirect[0..3]` (`atomicMax`).  `-DVSM` 64 streams first assemble a compact list of VSM pages crossed instance (`2–8` instead ~`300`) in `vsmInstSliceGpu_` / `vsmInstPagesGpu_` and instantly skip the instances out of the shadows.
  - `Jivat/shader/materials/cluster_bvh_eval.comp` (`base`, `-DHIZ`, `-DVSM`, `-DVSM -DVSM_EMIT`) — **Passage 2**  `cmd.dispatchIndirect(bvhIndirectGpu_, 0)`: distributes surviving leaves evenly across all SM GPU (`8` leaves × `8` clusters = `64` stream/workgroup). For `VSM`, the `emit=0` pass counts `pairDemand[bin]` from a compact list of instance pages and caches the incoming active cut clusters into the `vsmCutClustersGpu_`;  `emit=1` runs `dispatchIndirect(bvhIndirectGpu_, 16)` directly over `vsmCutClustersGpu_` without re-bypassing BVH.
  -  `ordered` (`deterministic on`) mode: both passes go deterministically to 1 stream according to the canonical order of children `0..3`.
- **Zero-rebuild CPU `prepareFrame` (`Jivat/common/graphics/clusterpagepool.{h,cpp}`):**  `bvhEnabled()`: Active instances by owner (`ownerInstIdsGpu_`) reassembled  `ownerInstDirty_` (0 reassemblies and 0 downloads of `pageTasks` per frame).

### Measurements of `ryzen-win` (`RTX 3080`, `2560×1440` Vulkan, `highpoly-84m` — 84M+ trio.)

| Mode (`highpoly-84m`, 1440p) | VRAM peak/cf. (MiB) | AppCadence staff (30 s) | `view-1` GPU p50 / p99 | `view-2` GPU p50 / p99 | `view-3` GPU p50 / p99 | `Visibility` (per-pass p50 / p95 / p99, ms) | `VSM-visibility` (p50 / p99, ms) |
|---|---:|---:|---:|---:|---:|---|---|
| Step 1.3 flat (`BVH=0, POOL=384`) | `4 462 / 4 012` | `1 820` (`60,7 FPS`) | `10,74 / 11,18` | `21,15 / 23,34` | `19,00 / 19,75` | v1 `0,037/0,040/0,318`<br>v2 `0,163/0,448/0,457`<br>v3 `0,169/0,459/0,462` | v1 `1,168 / 1,240`<br>v2 `9,208 / 11,601`<br>v3 `5,742 / 6,061` |
| **Step 1.4 BVH (`BVH=1, POOL=384`)** | **`4 326 / 3 844`** (`−1 521` phase 0) | **`2 558` (`85,3 FPS`, `+40,5%`)** | **`9,86 / 11,03`** (`101,4 FPS`) | **`11,91 / 12,93`** (`−43,7%`) | **`13,42 / 13,92`** (`−29,4%`) | v1 **`0,067/0,074/0,341`**<br>v2 **`0,082/0,353/0,397`**<br>v3 **`0,085/0,088/0,344`** | v1 **`0,406 / 0,422`** (`2,9×`)<br>v2 **`0,629 / 1,449`** (`14,6×`)<br>v3 **`0,634 / 0,655`** (`9,1×`) |
| ** 1.4 BVH LRU Stress Step (`BVH=1, POOL=32`)** | **`4 333 / 3 858`** (`1 641` zagr, `1 129` evik., `0 OOM`) | **`2 451` (`81,7 FPS`)** | **`10,20 / 10,57`** | **`12,99 / 14,01`** | **`14,05 / 14,50`** | v1 **`0,063/0,071/0,355`**<br>v2 **`0,076/0,348/0,375`**<br>v3 **`0,092/0,357/0,384`** | v1 **`0,421 / 0,437`**<br>v2 **`0,639 / 1,876`**<br>v3 **`0,671 / 0,698`** |

- **Backward compatibility `NEWWORLD g16` (`streaming-flythrough.bench`, 1440p):** `fly GPU p50 = 8,63 мс`, `run GPU p50 = 7,80 мс` (`128 FPS`), `Visibility p50 = 0,045 мс / p99 = 0,301 мс`, `VRAM пик 4 541 МиБ`, `oom=False`, `exit=0`.
- **Visual acceptance (`highpoly-shots.bench`, `bvh1` vs `bvh0`, 1440p):** all rocks, walls, squares, Khorinis, reflections and VSM shadows coincide on 100 % without holes, cracks and missing shadows (inter-block difference only from the animation of clouds / water / wind).

###  1.4 step checks and Phase result 1

- **MacBook ARM64 Metal:** `gothic-mesh-impostor-test --gpu` (**2 956 check-up, +GPU**:  `.clod` v3 live renderer + imposters and bit-by GPU contract `GPU BVH parallel == GPU BVH ordered == GPU Flat == CPU selectCutBvh == CPU ClusterLod::selectCut` in 8 perspectives, including `forceL0`, `forceTop` and partial frustum), `gothic-cluster-lod-test`, `gothic-island-content-test` (`42 588` checks) `gothic-island-program-test` (`835` checks), `scripts/engine_layers.py` (`0` violations `platform`), `scripts/debt.py check`, `scripts/check.py run` (`6/6`).
- **Windows (`ryzen-win`, RTX 3080, MSVC x64):** `gothic-cluster-lod-test.exe` (`0xdd9f85bc5ab1d0c3`), `engine-rpg-link` / layer guards, 6 run-off 1440p (`highpoly-84m`, `highpoly-shots`, `NEWWORLD g16`).
- **Linux (`dev-ubuntu`, GCC x64):** final 24-hourly headless `npc-day-parity` (`1 053` NPC, `178 759` Tics, `304 317` Lines, `181,9 с`, `ok=true`, `Worst events: none`).

### Phase-wide summary 1 (`highpoly-84m`, `2560×1440` RTX 3080)

| Stage | PR | VRAM (peak) | RtScene BLAS (MiB) | `Visibility` p50 (v2/v3, ms) | `VSM-visibility` p50 (v2/v3, ms) | `view-2 / view-3` GPU p50 (ms) |
|---|---|---:|---:|---:|---:|---:|
| Phase 0 (base `.clod` v2, L0 BLAS) | #2086 | `5 847` | `539,9` | `0,733 / 0,893` | `4,356` (v3) | `— / 14,11` |
| Step 1.1 (RT Fallback Proxy BLAS) | #2089 | `5 404` (`−443`) | **`86,7`** (`6,23×`) | `—` | `—` | — |
| Step 1.2 (64 KB of page + 4-way BVH) | #2090 | `4,36×` compression `.clod` | `86,7` | — | — | — |
| Step 1.3 (`ClusterPagePool` + LRU, flat) | #2094 | `4 387` (`−1 460`) | `86,7` | `0,163 / 0,169` | `9,208 / 5,742` | `21,15 / 19,00` |
| **Step 1.4 (2-Pass Indirect GPU BVH)** | **#2099** | **`4 326` (`−1 521`)** | **`86,7`** | **`0,082 / 0,085`** | **`0,629 / 0,634`** | **`11,91 / 13,42`** |
