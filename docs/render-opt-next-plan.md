# Next steps in rendering optimization

Status: Plan is formed after completion of 0–4 Nanite geometry phases (including PR #2116), 2026-12-07.<br>
Related documents: [virtual-geometry (Nanite)](nanite-geometry-plan.md), [tree-cluster (`tree_nanite`)](trees-nanite-plan.md), [modern-level graphics](graphics-plan.md), [phase report 2](../reports/engine/2026-12-07-nanite-phase2/README.md), [phase report 3](../reports/engine/2026-12-07-nanite-phase3/README.md), [phase report 4](../reports/engine/2026-12-07-nanite-phase4/README.md).

---

## How it works now

After the completion of the 0–4 phases of virtual geometry see (the detailed description of the current architecture and the logs of the steps  [`nanite-geometry-plan.md`](nanite-geometry-plan.md#how-it-works-now), [`trees-nanite-plan.md`](trees-nanite-plan.md#how-it-works-now) and 2–4) Phase Reports are compressed on `main`   64 KB (`ClusterPagePool`), 2 GPU `ClusterBVH`,  SW/HW `VisBuffer` + 2-Pass Hi-Z (`OPENGOTHIC_VISBUFFER=1`), cache of static pages VSM of the sun (`OPENGOTHIC_VSM_CACHE=1`), microtesselling display (`OPENGOTHIC_DISPLACEMENT=0`) and wind trees `.clod` v4 (`OPENGOTHIC_TREE_VISBUFFER=1`) on both backends - Vulkan and Apple Silicon Metal.

Five measured bottlenecks remain on the current main path:

1. **Landscape (`T_LANDSCAPE`) is passing by `VisBuffer`:** `.wcb` v7 already contains 64 KB pages and 4-ar BVH (`CookedChunk::toClusterPagesAsset()`),  `VisualObjects::get` and `isVisBufferEligible()` send all `DrawCommands::Landscape`  `GBuffer` (`1,25–1,80 мс` on `highpoly-84m`), generating 2×2 quad overdraw and closing the way to geometrical display of roads and pavers.
2. **Omni- VSM lamps are not cached, and `vsmCacheCopy` copies all the pages of the sun:** `VsmCache` it only serves solar pages, `VSM-static-dirty` passes omni (`casterMask == 1u`), all `pageOmniCount` faces are built anew each time frame `VSM-dynamic-overlay` (`1,55–1,78 мс` `VSM Total` in the city,)and `renderer_vsm.cpp` definitely `pageData` and copy all active solar pages through `vsmCacheCopy`.
3. **Low loading of `vis_disp_hw_raster.mesh` at `max_subdiv = 4`:** the mish shader processes exactly 1 patch (`≤ 15` vertices, `≤ 16` primitives) on the 64 stream group downloading only 25 % of streams (`2,67 мс` to `view-1-closeup` at `OPENGOTHIC_DISPLACEMENT=1`), which blocks the default display switch on.
4. **One megashader `vis_resolve.frag`:** full-screen passage performs branches POMdisplay, anti-tyling, windows, projections, foliage and crowns for each pixel of the screen increased (pressure on the screen VGPR/occupancy natively 1440p and closely).
5. ** `AlphaTest` geometry and other tree species:** masked materials (`Material::AlphaTest`) are deflected into `isVisBufferEligible()` and remain in the `GBuffer`;  `.clod` v4 only has `fir-a.firg` spruce without integration with the terminal imposto D6.6 (from here `256M` long-range `300 м` in `perf-trees.bench`).

---

## Consolidated budget and expected impact

### Baseline (according to 2–4 Phase reports RTX 3080 Vulkan)

| Scene/test bench | Permission and regime | Current results (after Phase 2–4) | Residual bottleneck | Source |
|---|---|---|---|---|
| `scripts/bench/highpoly-nanite.bench` (`view-1-closeup` / `view-2-flythrough` / `view-3-dense-city`) | `2560×1440` TAAU | Full frame: **9,294 / 12,655 / 13,558 ms**; `GBuffer` (`T_LANDSCAPE` + `AlphaTest`): **0,342 / 1,160 / 1,742 ms**; `VSM Total`: **0,564 / 1,549 / 1,780 ms** (`VSM-static-dirty` `0,050 / 0,190 / 0,049 мс`, `VSM-dynamic-overlay` `0,52–0,61 мс`, `VSM-rendering` `0,67–0,89 мс`) | `T_LANDSCAPE`  `AlphaTest` gives 2×2 overdraw in `GBuffer`; omni-the lamps and `vsmCacheCopy` are executed on each frame | [Phase 2](../reports/engine/2026-12-07-nanite-phase2/README.md), [Phase 3](../reports/engine/2026-12-07-nanite-phase3/README.md) |
| `highpoly-nanite` `view-1-closeup` (`4 м`, `OPENGOTHIC_DISPLACEMENT=1`) | `2560×1440` TAAU, `max_subdiv = 4` | **+2,966 ms** on `Disp` (`2,67 мс` `VisBuffer-Disp-HW` + `0,21 мс` `Resolve`) | `1` patch for 64 streaming group (`16/64` download) in `vis_disp_hw_raster.mesh` | [Phase 3](../reports/engine/2026-12-07-nanite-phase3/README.md) |
| `scripts/bench/perf-trees.bench` (`view-1..5`, 1 024 `fir-a.firg`, `480 289` trio.) | `1280×720→1440p` TAAU / native `1440p` | TAAU: **5,94 / 6,99 / 9,33 / 9,70 / 6,00 ms**; nativ `1440p`: **11,24 / 13,22 / 15,88 / 13,50 / 11,38 ms** | On `view-4` (`300 м`) cut `249 926` triug./tree (`256M` triug.) without an impostor; squatting `.clod` v4; native `1440p` rests on the megashader `vis_resolve.frag` | [Phase 4](../reports/engine/2026-12-07-nanite-phase4/README.md) |

### The Target Effect of Five Optimizations

| № | Optimization | Expected impact GPU | Target scenes and test benchs | Switches/rollbacks |
|---:|---|---:|---|---|
| **1** | Translation of landscape (`T_LANDSCAPE`) into `VisBuffer` | **−0,6…1,2 ms** (and access to road/paving display) | Khorinis, `NEWWORLD`, `highpoly-nanite.bench` (`view-2`, `view-3`) | `OPENGOTHIC_LANDSCAPE_VISBUFFER=0\|1` / `[INTERNAL] landscapeVisBuffer` + rollback `OPENGOTHIC_VISBUFFER=0` |
| **2** | Cache of static omni lamps VSM + pass extra `vsmCacheCopy` | **−0,6…1,1 ms** township | Town (`view-2`, `view-3`), `perf-harbour-night.bench`, `perf-house-night.bench`, `perf-market.bench` | `OPENGOTHIC_VSM_OMNI_CACHE=0\|1` / `OPENGOTHIC_VSM_CACHE=0` |
| **3** | Multi-patch packing  `vis_disp_hw_raster.mesh` (`4×` at `N ≤ 4`) | **−1,5…2,0 ms** ( `VisBuffer-Disp-HW` acceleration in `3–4×`, the path to default ON) | `highpoly-nanite.bench` (`view-1-closeup`, `4 м`, `OPENGOTHIC_DISPLACEMENT=1`), VSM-display | `OPENGOTHIC_DISP_MULTIPATCH=0\|1` + `OPENGOTHIC_DISPLACEMENT=0\|1` |
| **4** | Tile-based Material Binning for `vis_resolve` (`8×8` tiles: empty / light / heavy) | **−0,3…0,6 ms** | Native `2560×1440` and related species (`perf-trees.bench`, `highpoly-nanite.bench` `view-1`) | `OPENGOTHIC_VIS_TILE_BINNING=0\|1` |
| **5** | Masked (`AlphaTest`)  `VisBuffer` + other tree species on `.clod` v4 with imposters | **−0,3…0,6 ms** in nature + removal of the surge of **256M trio.** on `300 м` | Forests and nature `NEWWORLD`, `perf-trees.bench` (`view-4`), `perf-forest.bench`, `perf-meadow.bench` | `OPENGOTHIC_VISBUFFER_ATEST=0\|1` + `OPENGOTHIC_IMPOSTORS=0\|1` + `OPENGOTHIC_TREE_VISBUFFER=0\|1` |

---

## Dependencies and implementation

### Dependency graph

```text
  [3. Multi-patch packing in vis_disp_hw_raster.mesh]  (screen-locked VisBuffer/VSM)
  [2. Cash static omni VSM + skip vsmCacheCopy]   (isolated VSM / LightGroup)
  [5b. Offline conversion of tree species .clod v4]   (content, parallel)

  [1. T_LANDSCAPE -> VisBuffer]
         │
         ├──(extend vis_resolve: landscape_blend, grass_ground/track, slot-in)
         ▼
  [5a. AlphaTest -> VisBuffer]  +  [5c. Integration .clod v4 <-> Impostor D6.6]
         │
         ▼
  [4. Tile-based Material Binning for vis_resolve]  (classify the final matrix of materials)
```

### Recommended priority (steps 5.1–5.4)

1. ** 5.1 (parallel start): Optimization of 3 (Multi-patch packing), Optimization of 2 (Cache of omni Static Lamps VSM +  `vsmCacheCopy` pass) and offline 5 Optimization preparation (Tree breed conversion to `.clod` v4 with impostor atlases).**
   - *Justification:* these three directions do not intersect in files (`vis_disp_*` vs `vsm_*`/`lightgroup.*` vs  `cook-tree-clod` / `impostor_bake.py`), give the largest isolated gain in milliseconds at `OPENGOTHIC_DISPLACEMENT=1` and in a night city with lamps, and the pattern of 4 patch packaging is immediately transferred to the `vsm_disp_raster.vert` (`.mesh`). The cheaper `OPENGOTHIC_DISPLACEMENT=1` also reduces the risk of regression when the landscape is moved to the next level `VisBuffer`.
2. ** 5.2: Optimization of 1 (`T_LANDSCAPE` in `VisBuffer`).**
   - *Justification:* transferring `landscape_blend.glsl`, `grass_layers.glsl` and `grass_ground`/`grass_track` to `vis_resolve.frag` changes the layout of the descriptors and adds heavy branches of the material. It is not practical to perform tile-binning before this step is completed – the tiles classifier and the heavy `vis_resolve` variant would have to be redesigned twice.
3. ** 5.3: Optimization of 5 (`AlphaTest` to `VisBuffer` + finalization  `.clod` v4 tree species with terminal imposters D6.6).**
   - *Justification:* transfers bushes, ferns, fences and masked foliage from `GBuffer` to `VisBuffer`, closing the full range of materials for `vis_resolve` (including `BK_HASHED_ALPHA`, `BK_FOLIAGE`, `BK_CROWN`)a integration `.clod` v4 The Impostor Removes the Long Ceiling `256M` triangle `300 м`.
4. **Stage 5.4: Optimization 4 (`Tile-based Material Binning` for `vis_resolve`).**
   - *Justification:* is performed last on the already final matrix of materials (including landscape height-blend, road gauge, alpha test and wind skin of trees), providing maximum reduction of VGPR pressure and growth of occupancy in `VIS_RESOLVE_LIGHT` on Vulkan and Apple Metal.

---

## 1. Translation of landscape (`T_LANDSCAPE`) into `VisBuffer`

### Current state (checked in code)

- ** `.wcb` v7 format is already prepared, but not connected to the `ClusterPagePool`:**
  - `CookedChunk` (`OpenGothic/common/worldchunkbinary.h:346`, `OpenGothic/common/worldchunkbinary.cpp:777`) stores 13–15 (`bvhNodes`, `pageHeaders`, `pageData`, 64 Page CB + 4-arm BVH) and method `CookedChunk::toClusterPagesAsset()`, which is now being called **validation-only** in `worldchunkbinary.cpp:716`.
  - `CookedChunkSource` (`OpenGothic/common/worldchunkcookedsource.cpp`) reads `.wcb` for `mesh.clusterHierarchy` when assembling CPU mashlets in `PackedMesh` (`OpenGothic/common/graphics/mesh/submesh/packedmesh.cpp:499-532`) with exception triangles (`clusterTriangleSources`; `chunkTriangleLists` defined `common/worldchunksruntime.{h,cpp}`).
- **The Landscape Render Path Now:**
  - `Landscape::init` (`OpenGothic/common/graphics/mesh/landscape.cpp:26-102`) packs `material.landscapeMeta` (`LandscapeBlend::packMeta`) and `material.grass` (`Grass::autoParams`) by registering the chunk through the `visual.get(mesh, material, ..., DrawCommands::Landscape, texturePosition, &sub.texel, levels)`.
  - `VisualObjects::get(const StaticMesh&, ... DrawCommands::Type type ...)` (`OpenGothic/common/graphics/visualobjects.cpp:774-822`) hard assigns `obj.type = DrawCommands::Type::Landscape`, ignores `mesh.pagedAsset` and allocates the slugs through `DrawClusters`.
  - `isVisBufferEligible()` (`OpenGothic/common/graphics/visualobjects.cpp:47-56`) demand `type == DrawCommands::Static && mat.alpha == Material::Solid && !isGhost && deformCount == 0u`.  `Landscape` is going to `DrawCommands` → `GBuffer` (`main_lnd_{g,orm}*` from `main.vert` + `main_gbuffer.frag` with `-DFLAT_NORMAL`, `T_LANDSCAPE`) and `WorldView::drawHiZ` (`renderer.cpp:913`) and VSM via `DrawClusters`.
  - `Renderer::recordFrame` (`OpenGothic/common/graphics/renderer.cpp:880-886`) it only includes `visActive` when `((DrawCommands::hiddenTypes >> DrawCommands::Static) & 1u) == 0u && wview.hasPagedVisBufferInstances()`. When `captureLandscapeDepth` (`hiddenTypes = ~(1u << DrawCommands::Landscape)`) is captured, the `Static` type is hidden and all `VisBuffer` is shut down.
  - In shaders `VisBuffer` (`cluster_page_decode.glsl`, `vis_hw_raster.vert`, `vis_sw_raster.comp`, `vis_resolve.frag`) is already partially supported by `instanceId == 0xFFFFFFFFu` (world coordinates without an instance matrix, zero `motion` at `!hasInst`).
  - `LandscapeFarTiles` (`OpenGothic/common/graphics/landscapefartiles.h`, `fartiles.wft`)  4×4 controls long-range landscape tiles beyond the `enterDetailCm = 192 м` / `exitDetailCm = 256 м` threshold via `Landscape` and `PackedMesh` without `.wcb` BVH.
- **Gaps in `vis_resolve.frag` and conflict of descriptor slots:**
  -  `vis_resolve.frag` does not have `landscape_blend.glsl` (`applyLandscapeBlend`, `applyLandscapeBlendAfterGrass`, `LS_GROUND`/`PATH`/`ROCK`/`ROCK_STRIP`/`ROCK_STRIP_BOTH`,  `LandscapeSeamBuf` buffer on `L_LandscapeSeam = 27`), `grass/grass_layers.glsl` (`grassOwnLayers`, `grassOwnGround`, `GRASS_PAINT_PROBE`, cm. `main_gbuffer.frag:488-498, 558-569`), `grass/grass_border.glsl:9` (`L_GrassBorder = 26`), `grass/grass_track.glsl` and `grass/grass_ground.glsl` (`BK_GROUND | BK_VERGE | BK_TRACK`, `BK_GRASS`).
  -  `OpenGothic/shader/materials/materials_common.glsl:51-65` slots are occupied by `16..18` (`L_Orm = 16`, `L_FogLut = 17`, `L_FogLutMs = 18`),  `27` slot is divided between `L_TreePoses` (`T_OBJ`) and `L_LandscapeSeam` (`T_LANDSCAPE`),  `26` slot is between `L_EnvField` (`WATER`/`FORWARD`) and `L_GrassBorder` (`GBUFFER`).  `VisBuffer::resolve()` (`OpenGothic/common/graphics/visbuffer.cpp:623-676`) uses a compact layout `0..15` (`L_TreePoses` on a `15` slot, and `L_Orm` / `L_FogLut` not used).

### Technical Design of Changes

1. **Connecting `.wcb` v7 to `ClusterPagePool` and handling excluded triangles:**
   - Transmit `ClusterPages::Asset` from `CookedChunk::toClusterPagesAsset()` to `PackedMesh` / `Landscape` for chunks without triangles cut out (`excluded` is empty) or with rearrangement/post-rangel bitmask exclusion if chunk is modified by water or world edits.
   - Toss `pagedAsset` in `VisualObjects::get(Landscape)` and register Chunks in `ClusterPagePool` with `instanceId = 0xFFFFFFFFu` and category type `Landscape`. Save fallback to `DrawCommands::Landscape` for GLB chaps without `.wcb` v7, modified `LandscapeFarTiles` and non-standard chunks (until `fartiles.wft` has its own pages/BVH).
2. **Life cycles of `drawHiZ`, VSM and `hiddenTypes`:**
   - Add to `GpuInstance` (or `Bucket` / push mask constant visibility) feature of `Static` vs `Landscape` category for `cluster_bvh_traverse.comp` and `cluster_bvh_eval.comp`.
   - Update `visActive` to `Renderer::recordFrame`: the passage must be active if at least one of the layers (`Static` or `Landscape`), a concealment of the layer through `DrawCommands::hiddenTypes` (including `captureLandscapeDepth`) should only filter the corresponding category when circumventing the BVH.
   - Ensure participation of the transferred landscape from `DrawClusters` to `WorldView::drawHiZ` (`renderer.cpp:913`, via order 2-Pass Hi-Z `VisBuffer` early BVH-HiZ passage) and in shadow casting VSM (`V_Vsm` in `cluster_bvh_eval.comp`including `VsmCache` `StaticDirty`/`DynamicOverlay`).
3. **Porting of landscape material and wiring of bindings in `vis_resolve.frag`:**
   - Clearly distinguish landscape pixels (`instanceId == 0xFFFFFFFFu` or `Bucket::flags` bit) to activate `FLAT_NORMAL` (`isFlat()`), `encodeHintBits()`, zero `outMotion = vec2(0)` at `!hasInst`, and also call `applyLandscapeBlend`, `grassOwnLayers` / `grassOwnGround` (`GRASS_PAINT_PROBE`) and `grassGround` (`applyLandscapeBlendAfterGrass`).
   - Connect `landscape_blend.glsl`, `grass/grass_layers.glsl`, `grass/grass_ground.glsl` and `grass/grass_track.glsl` transmit analytical barycentric derivatives `dpdx/dpdy`, `duvdx/duvdy` instead `dFdx/dFdy`.
   - The conflict between `26` and `27` slots is safe for both consumers (`main_gbuffer.frag` and `vis_resolve.frag`): add `#ifndef L_LandscapeSeam` / `#ifndef L_GrassBorder` to `landscape_blend.glsl:29` and `grass_border.glsl:9` and redefined them to `vis_resolve.frag` on free slots of the compact layout of `VisBuffer::resolve()` (for example, `16` and `17`, not occupied in `vis_resolve.frag`), or to highlight non-overlapping slots in the entire table `materials_common.glsl` + `drawcommands.{h,cpp}` + `visbuffer.cpp`.
4. **Page pool budget (`OPENGOTHIC_CLUSTER_POOL_MB=384`):**
   - When actively streaming Near/Far chunks `NEWWORLD` take into account the growth in the number of resident root pages of the landscape and their share in the total pool limit, the budget `TextureBudget` (`OpenGothic/common/texturebudget.{h,cpp}`) and `ChunkResidency` (`VisualObjects::setTextureResidency`).

### Features of Vulkan and Apple Metal

- **Vulkan:** uses `visBuf64` (`uint64_t` SSBO with `atomicMax`), `hiz_pot_vis64` and 2-Pass retraction `vis_hiz_retest.comp` (`OPENGOTHIC_VISBUFFER_HIZ=1`). Large landscape triangles near the camera will go into HW Mesh Shader (`vis_hw_raster.mesh`), a small and distant Chunks - in a SW rasterizer (`vis_sw_raster.comp`) without a penalty of 2×2 quads and with amplification 2-Pass Hi-Z.
- **Apple Metal (`!use64`):** using `visIdTex_` (`visbuffer.h:92`, `R32U` color attachment) + `Depth32F` for HW and 2-pass-through `vis_sw_raster.comp` (`VISBUF_32_DEPTH` → `visDepth32_` and `VISBUF_32_ID` → `visSwId32_`) + `hiz_pot_vis32`. On both backends, `vis_resolve.frag` is executed according to the same scheme (`VISBUF_ATT` + `gl_FragDepth = resolvedDepth` on the backend Metal);  `LandscapeSeamBuf` and `GrassBorderBuf` must be checked buffer/texture argument fragment-Stages on Metal (limit `31` slot MSL).

### Files and symbols affected

- `OpenGothic/common/worldchunkbinary.{h,cpp}` (`CookedChunk::toClusterPagesAsset`), `worldchunkcookedsource.{h,cpp}`
- `OpenGothic/common/graphics/mesh/landscape.{h,cpp}`, `landscapefartiles.{h,cpp}`
- `OpenGothic/common/graphics/visualobjects.cpp` (`isVisBufferEligible`, `VisualObjects::get`), `clusterpagepool.{h,cpp}`, `visbuffer.{h,cpp}`, `drawcommands.{h,cpp}`, `renderer.cpp` (`visActive`, `drawHiZ`), `OpenGothic/common/texturebudget.cpp`
- `OpenGothic/shader/materials/cluster_bvh_{traverse,eval}.comp`, `vis_resolve.frag`, `materials_common.glsl`, `landscape_blend.glsl`, `OpenGothic/shader/grass/{grass_layers,grass_border,grass_track,grass_ground}.glsl`

### Verification criteria and scenarios

- **Test environments:** `scripts/bench/highpoly-nanite.bench` (`view-2-flythrough`, `view-3-dense-city`) and `NEWWORLD ×1` / `g16` (`streaming-flythrough`); target gain of **−0,6…1,2 ms** total due to unloading of `GBuffer` and better Hi-Z cut-off.
- **Parity and contracts:** pair comparison `OPENGOTHIC_LANDSCAPE_VISBUFFER=1` vs `0` (`MAE ≤ 0,5/255`), checking the absence of seams at the joints of the 64 m  `captureLandscapeDepth`, the boundaries of the road/grass and `BK2_STREAM_BED`; `gothic-cluster-lod-test`, `gothic-mesh-impostor-test --gpu`, `gothic-fartiles-contract`, 24 `npc-day-parity` (Bitwise Simulation Match).

---

## 2. Cache of static omni lamps VSM and pass the excess `vsmCacheCopy`

### Current state (checked in code)

- **Cash VSM (`VsmCache`, `OpenGothic/common/graphics/vsmcache.h`, `OpenGothic/common/graphics/renderer_vsm.cpp:239-337`):**
  - `VsmCache` keeper `staticPageData` (`8192×8192`, `MaxPhysicalPages = 4096`, `TableDim = 32`, `TableMips = 16`, `DispMaxMip = 2u`), `cacheTags` (`32×32×16` `ivec4`), `cacheAlloc`, `cacheDraw`, `dirtyVsm`, `dirtySlots`, `copyPairs`.
  - In `vsm_cache_sync.comp:39-41` (`if(pageD == 0u || (pageD & 0xFFFEu) != 0u) return;` — `vsm_alloc_pages.comp:41` it says `(pageId << 16u) | prime`,  omni pages are in `pageTblOmni[]`) cached only by `1×1` sun pages.
  -  `vsm_visibility_pass.comp:415-416` (`if(push.casterMask == 1u) return;`) and `cluster_bvh_eval.comp:280, 485` (`skipOmni = (casterMask == 1u)`) at `casterMask == 1u` (`VSM-static-dirty`) omni pages are completely skipped. All `pageOmniCount` active faces of lamps are built anew on each frame in the aisle `VSM-dynamic-overlay` (`casterMask == 2u`, `renderer_vsm.cpp:315, 327-335`).
- **Tracking movement and flickering in `LightGroup` (`OpenGothic/common/graphics/lightgroup.{h,cpp}`):**
  - `LightGroup` it already separates color/shimmering mutations (`setColor`, causes only `markAsDurty(id)`) and spatial changes (`setPosition`, `setEnabled`, `setRange`) that cause the color/shimmering mutations to occur `noteSpatialChangeLocked(id)` (`lightgroup.cpp:462-482`). City torches and fires shimmer in color, without changing position and `maxRange`.
- **Excess `vsmCacheCopy` and complete cleaning `pageData` (`renderer_vsm.cpp:315-326`, `vsm_cache_sync.comp:86-90`, `vsm_cache_copy.frag`):**
  - On each frame, `renderer_vsm.cpp:321` definitely cleans all `pageData` (`8192×8192` D16) in `0.f` (`cmd.setFramebuffer({}, {pageData, 0.f, Tempest::Preserve})`),  `vsm_cache_sync.comp` adds to `copyPairs[]` each active cache Sun Page (`cacheDraw[5]` = `vsmCacheCopy` instanceCount) – even for blank pages without a single dynamic object.
  - Current consumers `vsm.pageData` (`vsmPageAtlas`): `lighting/direct_light.frag` (`direct_light_vsm*`, `shaders.cpp:620`, `renderer_lighting.cpp:48-52`; whereas `vsm_direct_light.frag` is compiled only as debugging `vsm_dbg.frag`, `OpenGothic/shader/CMakeLists.txt:733`), `lighting/light.frag`, `lighting/light_vol.frag` (`renderer_sky.cpp:371`), `virtual_shadow/vsm_fog_shadow.comp` (`renderer_sky.cpp:518`), `sky/fog.frag:57`, `water/waterfall_mist.frag:20`, `water/waterfall_particles.frag:32`, `hair/hair_oit.frag:37`, `materials/main_water.frag` / `main_translucent.frag` (`drawcommands.cpp:284`) and `pfxbucket.cpp:1298`.

### Technical Design of Changes

1. **Cache of static faces of omni lamp (`VsmOmniCache`):**
   - Add to `LightGroup` a spatial revision counter to the lamp (`spatialEpoch` / `staticShadowRev`), which is incremented in `noteSpatialChangeLocked` when changing position, radius or activity, but **not** when changing `setColor`.
   - Enter `VsmCache` cache table omni facets `MaxLights × 6` tagged with `(spatialEpoch, worldStaticRev, faceSize, staticSlot)` and physical allocator of rectangular blocks (`1×1`, `1×2`, `2×2`, `1×4`, `4×4` patterned `vsm_alloc_pages.comp:183-187`) generally `staticPageData` (through buddy/ladder allocator) or in a dedicated static omni atlas.
   - In `vsm_cache_sync.comp` (or `vsm_omni_cache_sync.comp`) check `pageTblOmni[lightId * 6 + face]`: when it enters the cache, the edge does not fall into `StaticDirty`, a if you miss or change `faceSize` / `spatialEpoch` / `worldStaticRev` is put in `dirtyVsm` (`casterMask == 1u`).
   - Allow `runClusterOmni` to `vsm_visibility_pass.comp` and `cluster_bvh_eval.comp` at `casterMask == 1u` (`StaticDirty`, only static `!isDynamicCluster` clusters and only on the edges of `dirtyVsm`),? `VSM-dynamic-overlay` (`casterMask == 2u`) check in omni- cycle only dynamic clusters (`isDynamicCluster`), passing the dynamic overlay flag to the edge.
2. **Elimination of excess `vsmCacheCopy` and spot cleaning `pageData`:**
   - Since `wview.visibilityVsm(..., VsmPassMode::DynamicOverlay)` is `renderer_vsm.cpp:315` **already in place `vsmCacheCopy`** (`lines 321-325`), no phase shifting is required. Two implementation options are permissible (the choice is fixed by the measurement of memory and the complexity of consumer editing):
     - **Option A (direct reading of `staticPageData` for clean pages):** tag all clean pages without dynamic casters in `pageTbl` / `pageTblOmni` with a `VSM_PAGE_STATIC_BIT` bit (`hasDynamicOverlay == 0`). Clean pages are not allocated a slot in `pageData` and are not formed `copyPairs[]`; `pageData` it is only cleared for dynamic slots (via `vsm_cache_clear`) and `vsmCacheCopy` only copies pages from the game `hasDynamicOverlay == 1`. Requires to add `staticPageData` reading on the `VSM_PAGE_STATIC_BIT` bit to all `vsm.pageData` consumers, but saves both copying and slots `pageData`.
     - **Option B (conditional `vsmCacheCopy` in a single unit `pageData`):** `DynamicOverlay`  `hasDynamicOverlay` is set, and `vsm_cache_copy` only copies the affected pages (along with point cleaning of dynamic slots via `vsm_cache_clear` instead of full `Clear 0.f`, if the slot has kept static content). Does not affect 10+ shaders-consumers, but consumes `pageData` slots for active pages.

### Features of Vulkan and Apple Metal

- **Vulkan:** `vsm_cache_clear` / `vsm_cache_copy` they are used as fast fragments of the `pageData` / `staticPageData`;  `light.frag` is the default PCSS (`omniShadowTaa`) reading `pageTblOmni` and `omniGatherFace`.
- **Apple Metal (TBDR):**  `cmd.setFramebuffer({}, {pageData, 0.f, Tempest::Preserve})` for `8192×8192` D16 is especially expensive on TBDR tile memory (extra store/load cycles) therefore, the rejection of blind complete cleaning of `pageData` and the skipping of excess `vsmCacheCopy` on Metal give a double payoff. When upgrading `vsm_list_pages.comp` / `vsm_alloc_pages.comp`, avoid  `barrier()` in shared memory ( `vsm_list_pages.comp:63` already recorded `//NOTE: very slow on mac`). On Metal in `light.frag` used `VSM_LAMP_HARD` (`vsmLampSoft=0`),  `pageTblOmni` addresses are identical to Vulkan, and the cache logic is the same.

### Files and symbols affected

- `OpenGothic/common/graphics/vsmcache.h`, `renderer_vsm.cpp`, `renderer.h`, `lightgroup.{h,cpp}` (`noteSpatialChangeLocked`)
- `OpenGothic/shader/virtual_shadow/{vsm_common.glsl,vsm_cache_sync.comp,vsm_cache_copy.vert,vsm_cache_copy.frag,vsm_list_pages.comp,vsm_alloc_pages.comp,vsm_visibility_pass.comp,vsm_cull_meshlets.comp}`
- `OpenGothic/shader/materials/cluster_bvh_eval.comp`
- In the case of choice A, also: `vsm_sun_shadow.glsl`, `direct_light.frag`, `light.frag`, `light_vol.frag`, `vsm_fog_shadow.comp`, `fog.frag`, `waterfall_{mist,particles}.frag`, `hair_oit.frag`, `main_{water,translucent}.frag`, `renderer_{lighting,sky}.cpp`, `drawcommands.cpp`, `pfxbucket.cpp`

### Verification criteria and scenarios

- **Test environments:** `scripts/bench/highpoly-nanite.bench` (`view-2`, `view-3`), `scripts/bench/perf-harbour-night.bench`, `scripts/bench/perf-house-night.bench`, `scripts/bench/perf-market.bench` with `OPENGOTHIC_VSM_STATS=1`; targeted winnings of **−0,6…1,1 ms** in the city.
- **Correctness and contracts:** mandatory check of flickering torches/bonfires (100 % cache hit without redrawing the statics), passing of a moving NPC/hero within radius lamps (instant border crossing to `DynamicOverlay` without residual shadows or flickering), `faceSize` changes when the camera is approaching and resize/reset cache; `gothic-vsm-grid-test`, `gothic-mesh-impostor-test --gpu` (`vsmCacheMae == 0`).

---

## 3. Multi-patch packing in `vis_disp_hw_raster.mesh`

### Current state (checked in code)

- `OpenGothic/shader/materials/vis_disp_hw_raster.vert` (`lines 1–309`) compiled as `-S vert` dually and `-S mesh` (`OpenGothic/shader/CMakeLists.txt`).  `.mesh` is defined as `layout(local_size_x = 64) in;` and `layout(triangles, max_vertices = 64, max_primitives = 64) out;`, with one workgroup processing exactly one patch (`hwIdx = gl_WorkGroupID.y * gl_NumWorkGroups.x + gl_WorkGroupID.x`).
- `OpenGothic/shader/materials/vis_disp_split.comp` (`lines 1–282`):
  - For clusters with `sMaxN <= 1u` uses a fast path `DISP_PATCH_WHOLE_CLUSTER`.
  - For `sMaxN > 1u`, each visible base triangle is written in `visDispPatches[]` as `uvec2(visClusterIdx, primId | ((e01 - 1) << 6) | ((e12 - 1) << 9) | ((e20 - 1) << 12))`, where `e01, e12, e20` ∈ `[1..8]`, `N = max(e01, e12, e20)`.
  - `visDispIndirect_` (`visbuffer.cpp:210-218, 300-320`)  `VkDrawMeshTasksIndirectCommandEXT` (`[4..7]`) contains one command and `vis_disp_hw_raster.vert:208` reads `gl_NumWorkGroups.x`.
- In the presidium `max_subdiv = 4` (`N ≤ 4`):
  - patch-top: `(4 + 1) * (4 + 2) / 2 = 15`;
  - microtriangles in the patch: `4 * 4 = 16`.
  - In the end 64 flows (and budgets 64/64 the slugs are only) working at the exit **16 flow (25 %)**,  workgroup is overvalued in **4×** (`2,67 мс` per `highpoly-84m` `view-1-closeup`).
- A similar pattern is used in the shadow display VSM: `OpenGothic/shader/virtual_shadow/vsm_disp_split.comp` and `vsm_disp_raster.vert` (`.mesh`, `local_size_x = 64`, `max_vertices = 64, max_primitives = 64`).

### Technical Design of Changes

1. **Binning patches on queues in `vis_disp_split.comp`:**
   - Divide the `visDispPatches` stream into three queues/bands (or two compacted ones + whole-cluster):
     - **Line A (`N ≤ 1`):** `DISP_PATCH_WHOLE_CLUSTER` (entire cluster, 1 on workgroup, unchanged);
     - **queue B (`2 ≤ N ≤ 4`):** **Multi-patch 4×** — up to 4 patches on 1 workgroup (`4 × 15 = 60 ≤ 64` vertices, `4 × 16 = 64 ≤ 64` primitives);
     - **queue C (`5 ≤ N ≤ 8`):** `Single-patch` — 1 patch on workgroup (`≤ 45` vertices, `≤ 64` primitives).
   - Form a compacted index/group buffer for B queue in `vis_disp_split.comp` with indirect `ceil(cntN4 / 4)` workgroups arguments (taking into account the tail of the `1..3` patch in the latter group through border check or sentinel `0xFFFFFFFFu`). Expand `visDispIndirect_` to separate indirect commands and run the corresponding `drawIndirect` in `VisBuffer::rasterizeHw` (`visbuffer.cpp`).
2. **Packed bag shader (`vis_disp_hw_raster.mesh`):**
   - In multi-patch variant (`N ≤ 4`) break down 64 stream workgroup on 4 subgroups by 16 streams: `subPatch = lane >> 4u` (`0..3`), `subLane = lane & 15u` (`0..15`).
   - Select `shared` arrays on the 4 base triangle (positions, normals, smooth displacement normals, UV, material parameters `Displacement`, `patchIdx`, rib factors `e01/e12/e20`). Each subpatch decodes its base triangle, after which `SetMeshOutputsEXT(totalVerts, totalPrims)` emits a total of `60` vertices and `64` primitives.
   - `vis_disp_hw_raster.mesh` divides a fragmented shader with `vis_hw_raster*.frag` (`shaders.cpp:1042`, `vis_hw_raster.frag:15`) taking a single `perprimitiveEXT flat in uint visClusterAndPrim` (`VIS_ID_DISPLACED_BIT | ((patchIdx + 1u) << 7u) | localMicroId`). Each `subPatch` subpatch must be written to `visClusterAndPrim` **own `patchIdx`** and local `localMicroId` to `[0..15]`,  `vis_resolve.frag` to decode the correct source patch.
   - **Water resistance invariant:** the formula for crosslinking ribs (`vis_displacement.glsl`, canonical ordering of `dispLessPos`) within the `subPatch` subgroup must remain bitwise identical to the single-patch path.
3. **Symmetrical transfer to VSM:**
   - Apply the same 4 patch package (`N ≤ 4`) to `vsm_disp_split.comp` and `vsm_disp_raster.vert` (`.mesh`).

### Features of Vulkan and Apple Metal

- **Vulkan:** uses `vkCmdDrawMeshTasksIndirectEXT` with 2D network of `(gx, gy)`  `visDispIndirect_`; in `max_subdiv = 4`, the number of mesh groups drops to `4×` and the loading of subgroups (32 stream on NVIDIA) grows from 50 % (or 25 % on 64 waves GPU) to 100 %.
- **Apple Metal (`Opts::doMeshShading = true`):**  `OpenGothic/lib/Tempest/Engine/gapi/metal/mtdevice.mm:576-583` and `mtpipeline.cpp:176-206` devices Apple7+ (`M1` and later) compiling `vis_disp_hw_raster.mesh` to MSL `[[mesh]]`  `MTL::MeshRenderPipelineDescriptor` (`MaxTotalThreadsPerMeshThreadgroup = 64`). On Apple Silicon, the width of SIMD is equal to **32** (`64` stream = 2 SIMD group) so 4 patch for 16 streams are laid exactly on the 2 patch to the SIMD group without cross-divergence in calculating the tops;  `barrier()` before `SetMeshOutputsEXT` remains mandatory, and `threadgroup` memory on the 4 base triangle (`< 2 КиБ`) is freely placed in the limit `32 КиБ`. Indirect `OpenGothic/lib/Tempest/Engine/gapi/metal/mtcommandbuffer.cpp` run must correctly handle 0 and small indirect counters with separate commands `visDispIndirect_`. Vertex (`vis_disp_hw_raster.vert` `-S vert`) and compute SW (`vis_disp_sw_raster.comp`) fallback- Paths remain unchanged.

### Files and symbols affected

- `OpenGothic/common/graphics/visbuffer.{h,cpp}` (`VisBuffer::rasterizeHw`, `visDispIndirect_`), `shaders.{h,cpp}`, `OpenGothic/shader/CMakeLists.txt`
- `OpenGothic/shader/materials/{vis_disp_split.comp,vis_disp_hw_raster.vert,vis_displacement.glsl}`
- `OpenGothic/shader/virtual_shadow/{vsm_disp_split.comp,vsm_disp_raster.vert}`
- `OpenGothic/lib/Tempest/Engine/gapi/metal/mtcommandbuffer.cpp` (indirect mesh dispatch checks in multiple bursts)

### Verification criteria and scenarios

- **Test environments:** `scripts/bench/highpoly-nanite.bench` (`view-1-closeup`  `4 м` with `OPENGOTHIC_DISPLACEMENT=1`, `max_subdiv = 4`);  **−1,5…2,0 ms** (`VisBuffer-Disp-HW` from `2,67 мс` to `~0,7–0,9 мс`, total `Disp` surcharge at default inclusion limits).
- **Invariance and contracts:** bitwise or `MAE ≤ 0,001/255` parity between `OPENGOTHIC_DISP_MULTIPATCH=1` and `=0` on `view-1-closeup` and on VSM display shadows `0` holes at patch joints (`sweepMaxHoles == 0`), a tail group of 1/2/3 patches without garbage triangles; `gothic-cluster-lod-test`, `gothic-mesh-impostor-test --gpu` (check-up Apple Metal).

---

## 4. Tile-based Material Binning for `vis_resolve`

### Current state (checked in code)

- `VisBuffer::resolve()` (`OpenGothic/common/graphics/visbuffer.cpp:623-676`) performs one full-screen `cmd.draw(nullptr, 0, 3)` pass with a single fragmented `vis_resolve.frag` (`819` lines).
- In this module, all the branches of materials are compiled: `vis_tree_deform.glsl`, `lighting/crown_light.glsl` (`BK_CROWN`), `vis_displacement.glsl` + height gradients are normal `material_projection.glsl` (`visProjectionPlanes`), `parallax.glsl` (6–20 steps raymarch POM), hex anti-thyling (`antitileCell`/`Slope`/`Orm`), `window_glow.glsl` (`BK_WINDOW`), `hearth_fire.glsl` (`emberBreath`), `specular_aa.glsl` (`VF_SPECULAR_AA`), `BK_FOLIAGE`, `BK_SSS` (`BK2_SHEEN` in `drawbuckets.h:141` is now excluded  `sheen > 0` in `isVisBufferEligible` and `vis_resolve.frag` does not run). After 1 Optimization, `landscape_blend.glsl` and `grass_ground`/`grass_track` will be added, and after 5 Optimization, branches will be added `AlphaTest` / `BK_HASHED_ALPHA`.
- A single megashader forces the driver to reserve VGPR for the hardest path for each pixel ( `view-1-closeup` `Resolve` already occupies `~0,85 мс`, taking into account the display) although a significant portion of tiles are either empty (sky/water – `discard` on `818`) or contain only a simple tiles `albedo + normal + ORM + SpecularAA`.
- **Critical detail `vis_resolve.frag:803-811`:** although textures are sampled through analytical derivatives of `textureGrad`,  `specularAaRoughness` function in uniform control flow causes **`dFdx(shadedNormal)`, `dFdy(shadedNormal)`, `dFdx(clusterTag)`, `dFdy(clusterTag)`** by hardware 2×2 pixel quad.

### Technical Design of Changes

1. ** 1 — Compute classification of `8×8` tiles (`vis_tile_classify.comp`):**
   - Size of `8×8` (`64` stream per tile;  `2560×1440` is `320×180 = 57 600` tiles).
   - Each thread reads the winner of its pixel on Vulkan from `visBuf64_` (`VISBUF_64`), on Apple Metal (`VISBUF_ATT`, `visbuffer.cpp:498-574`, `vis_resolve.frag:281-294`) – from `visIdTex_` (`R32U`) and active `swActive32` from `visDepth32_` + `visSwId32_`, comparing `visPayload[]`, `bucket[]` and `visDispPatches[]` to determine material flags.
   - Through `shared uint sTileMask` (`atomicOr`), the tile is classified into three baskets:
     - **`TILE_EMPTY`:** no valid `VisBuffer` pixel in `8×8` → tile is completely skipped (savings on sky, water and transparency);
     - **`TILE_LIGHT`:** basic PBR/ORM + `SpecularAA` + plain foliage/wind color + `motion vectors` (no expensive procedural cycles and layers);
     - **`TILE_HEAVY`:** in the tiles there is at least one pixel with **POM (`parallax > 0`), geometric display (`isDisplaced`), `antitile`, `BK_PROJECTION`, `landscape_blend` / `grass_ground`, `BK_WINDOW`, `emberBreath` or `vis_tree_deform`**(At a proven benefit for the VGPR A third intermediate bin is possible, for example, separately under `vis_tree_deform` or `landscape_blend`).
   - Writes compact coordinate lists of `tileCoords[]` (`uint16 x, uint16 y` in `uint`) and two indirect arguments `VkDrawIndirectCommand` (`vertexCount = 6`, `instanceCount = lightTileCount / heavyTileCount`).
2. ** 2 Passage – Instant `8×8` fragmentary tile quads (`vis_tile_quad.vert` + variants `vis_resolve.frag`):**
   - Top shader `vis_tile_quad.vert` by `gl_InstanceIndex` / `gl_VertexIndex` deploys `8×8` pixel quad of the desired tile.
   - `vis_resolve.frag` splits through a preprocessor into two compiled versions:
     - **`VIS_RESOLVE_LIGHT` (`vis_resolve_light*.frag`):** code and bindings POM, `vis_displacement` microtesselation, `antitile`, `projection`, `landscape_blend`, `window_glow`, `hearth_fire` minimum expenditure VGPR maximum GPU occupancy;
     - **`VIS_RESOLVE_HEAVY` (`vis_resolve_heavy*.frag`):** complete set of branches (plus `HISTORY_OWNER` permutation, where required).
   - **Why fragmentary `drawIndirect` quada `8×8`not compute `imageStore`:**
     1. Size `8×8` multiple `2×2`This is why the pixel quads are stored and `dFdx/dFdy` in `specularAaRoughness` (`vis_resolve.frag:803-811`) without rewriting subgroup quad-swaps / shared LDS;
     2.  `VISBUF_ATT` (`gl_FragDepth = resolvedDepth`) and the entry to `gbufDiffuse`/`Normal`/`Orm`/`Motion`   render pass before the same `view.drawGBuffer`!

### Features of Vulkan and Apple Metal

- **Vulkan:** compute- `vis_tile_classify.comp` classifier is executed before `GBuffer` render pass with barrier `ComputeWrite → IndirectRead | Vertex/FragmentRead`; two `cmd.drawIndirect` (`LIGHT` and `HEAVY`) calls in one render pass are used existing `visBuf64_` and recording `GBuffer` attachments.
- **Apple Metal (TBDR, critical architectural requirement):**  Apple Silicon tile-based deferred renderer holds `gbufDiffuse`, `gbufNormal`, `gbufOrm`, `gbufMotion` and `Depth32F` superfast on-chip **tile memory** inside `MTLRenderCommandEncoder`.  `vis_resolve` transfer to compute `imageStore` would force unloading G-Buffer in DRAM and would destroy the TBDR fusion `view.drawGBuffer`. The selected ** `8×8` -instant fragmentary quads via `drawIndirect` within the same render pass** circuit fully retains TBDR caching, is compatible with `gl_FragDepth = resolvedDepth` on `!use64`, cuts off empty tiles and reduces register peak on 32 streaming SIMD group Apple GPU. You need to check the correct processing of `cmd.drawIndirect` with `instanceCount == 0` in `OpenGothic/lib/Tempest/Engine/gapi/metal/mtcommandbuffer.cpp`.

### Files and symbols affected

- `OpenGothic/common/graphics/visbuffer.{h,cpp}` (`VisBuffer::resolve`, buffers of lists of tiles and indirect commands, reading `visIdTex_`/`visDepth32_`/`visSwId32_`), `shaders.{h,cpp}`, `renderer.cpp` (`drawGBuffer`)
- `OpenGothic/shader/CMakeLists.txt`
- `OpenGothic/shader/materials/vis_tile_classify.comp` (new,) `vis_tile_quad.vert` (new), `vis_resolve.frag` (permutations `VIS_RESOLVE_LIGHT` / `VIS_RESOLVE_HEAVY`)

### Verification criteria and scenarios

- **Test environments:** `scripts/bench/perf-trees.bench` natively `2560×1440`, `scripts/bench/highpoly-nanite.bench` (`view-1-closeup`, `view-3-dense-city`); target winnings of **−0,3…0,6 ms** on the pass `VisBuffer-Resolve`.
- **Bit-parity and tiles boundaries:** `OPENGOTHIC_VIS_TILE_BINNING=1` vs `0` (`MAE == 0` or `≤ 0,05/255`), no seams at the edges of `8×8` tiles for `SpecularAA` (`dFdx`/`dFdy`),  `lightTileCount == 0` or `heavyTileCount == 0`, passing `gothic-mesh-impostor-test --gpu` on the Metal.

---

## 5. Masked (`AlphaTest`)  `VisBuffer` and other tree species on `.clod` v4 with imposters

### Current state (checked in code)

- **`AlphaTest` completely excluded from `VisBuffer`:**
  - `isVisBufferEligible()` (`OpenGothic/common/graphics/visualobjects.cpp:47-56`) demand `mat.alpha == Material::Solid`. All bushes, ferns, hedges, fences, `BK_HASHED_ALPHA` glTF `MASK` and card foliage go into the `DrawCommands` → `GBuffer` (`main_obj_g_at_orm*`).
  -  `vis_hw_raster.frag` is given `layout(early_fragment_tests) in;`, not `vis_hw_raster`,  `vis_sw_raster.comp` does not bind `textureMain[]` / `samplerMain` and does not perform `alphaThreshold()` (`main_frag_common.glsl:167-185`).
  -  `OpenGothic/common/graphics/mesh/submesh/packedmesh.cpp:521` `material.alpha == Material::AlphaTest` blocks simplification of parent group (`blocked[c.parentGroup] = 1`).
- ** `.clod` v4 trees and terminal impostores:**
  - Packaging `content-convert cook-tree-clod <glb|firg> <materials.json> <target.glb> [rig.json]` (`scripts/convert/convert.cpp:1245`, `.clod` v4 in `OpenGothic/common/graphics/mesh/clusterpages.h`) and 32-bit wind skin (`ClusterFlagTreeSkin`, `TreeBone`, `tree_pose.comp`, `vis_tree_deform.glsl`) are already in operation, but are brought to spruce only `fir-a.firg` ([phase report 4](../reports/engine/2026-12-07-nanite-phase4/README.md)).
  -  `OpenGothic/common/resources.cpp:844-905` `.clod` v4 s `hasTreeRig()` already loads as `multiLevel`; impostor (`impostor.vert`/`.frag`, `OpenGothic/tests/mesh_impostor_test.cpp` / `gothic-mesh-impostor-test --gpu` contract) is loaded when `source->impostor.px > 0.f && MeshLevels::impostorsEnabled()`.  `Resources::implLoadMeshImpostor` (`OpenGothic/common/resources.cpp:606`) is banned from `if(!mat.isSolid() ...)` (although `scripts/content/impostor_bake.py:197` is already baked into `AlphaTest` foliage). In Phase 4, `perf-trees.bench` measurement on `fir-a.firg` was performed by the **without** terminal imposter because of what on `view-4` (`300 м`) undiluted cut `249 926` triug. × `1 024` tree gave **256M trio.** in the frame.
  - The remaining tree species from [`trees-nanite-plan.md`](trees-nanite-plan.md#order-of-breeds-and-species-acceptance) (tall spruce and spruce groups, oak, small deciduous, semi-naked/dry, young) have not yet been translated to `.clod` v4 with imposters.

### Technical Design of Changes

1. **Part A: Support for `AlphaTest` in `VisBuffer`:**
   - Allow `mat.alpha == Material::AlphaTest` to `isVisBufferEligible()` (`visualobjects.cpp`) by storing special materials in `DrawCommands`  (`hair`, `strand`, `eye`, `skin`, `wrinkle`, `detailNormal`, `sheen > 0`, `isStreamBed`, `aquaticFlora != 0`, `waterfallKind != None`).
   - Select `ClusterPagePool` / `cluster_bvh_eval.comp` / `vis_hiz_retest.comp` indirect queues for `AlphaTest` clusters (by analogy with 1-sided and 2-sided line-in `visDrawIndirectGpu_`, with `BK_TWO_SIDED` support `AlphaTest`).
   - Add a HW rasterizer permutation `vis_hw_raster_at.{vert,mesh,frag}` (or `-DATEST`):
     - Expand `vis_hw_raster.{vert,mesh}` by transferring `uv` (with `uvScale` / `texAnim`), `bucketId` (for `diffuseFrames`) and `color`.
     - In `vis_hw_raster_at.frag`, remove `layout(early_fragment_tests) in;`, bind `textureMain[]` + `samplerMain`, sampl alpha (multiply by `vertexColor.a` at `VT_COLOR`) and perform `discard` by `alphaThreshold()` (including `BK_HASHED_ALPHA` TAA dither by `gl_FragCoord.xy` and) **up to** of any depth record/identifier.
     - ** `BK_HASHED_ALPHA` isolation from early Hi-Z:** in `main_frag_common.glsl:185-186`, stochastic alpha is excluded from `drawHiZ` by the `1.0 - 0.5/255.0` threshold so that the semi-transparent edges do not obscure objects behind. V `VisBuffer` cluster `BK_HASHED_ALPHA` they should not be in the early pyramid Hi-Z (They should be sent to the later stages of the process `hiz_pot_vis*` / `vis_hiz_retest.comp`).
   - **Routing of small `AlphaTest` clusters (HW vs SW):** basic optionally `AlphaTest` whole `vis_hw_raster_at` (Avoiding Alpha Aliasing Without Hardware `dFdx/dFdy` in compute); if profiling shows a high cost of HW-setup on dense fine foliage, add `vis_sw_raster_at.comp` with analytical `duvdx/duvdy` gradients on the screen coordinates of the `sClip[3]` vertices and `textureGrad`.
   - Support `BK_HASHED_ALPHA` / `AlphaTest` hint bits in `vis_resolve.frag` (`encodeHintBits()`), maintain parity with `main_gbuffer.frag` (`T_OBJ` + `ATEST`) and `VSM` (`T_Vsm`).
2. **Part B – Transfer of other tree species to `.clod` v4 and pairing with impostors D6.6:**
   - Remove the `!mat.isSolid()` restriction in `Resources::implLoadMeshImpostor` (`OpenGothic/common/resources.cpp:606`) `Material::AlphaTest`.
   - Link `ClusterPagePool` cut and LOD impostor switching to `VisualObjects::preFrameUpdateLevels()` (`visualobjects.cpp:1451-1458`): for `.clod` v4 `treeBough == nullptr`, therefore, in the first step, use the verified threshold switching of D6.6 over `setInstanceShadowOnly` (`visualobjects.cpp:684, 1564`) when the screen size drops below `impostor.px` (with hysteresis all the way into the undiluted root of `.clod` on `fir-a`), keeping the rough shadow slices (`SunCaster` / `setImpostorShadow`) in the `vsm_visibility_pass.comp`. If you need a smooth transition, additionally transfer `boughJointFade` / `boughBandCovers` to `VisBuffer` + `impostor.frag`.
   - Carry out batch conversion of the remaining breeds from [`trees-nanite-plan.md`](trees-nanite-plan.md#order-of-breeds-and-species-acceptance) (high spruce, spruce groups, oak, small deciduous, semi-naked/dry, young) through `content-convert cook-tree-clod` and `scripts/content/impostor_bake.py` (12×12 atlases) with paired visual acceptance clips for each breed.

### Features of Vulkan and Apple Metal

- **Vulkan (`visBuf64`):** `visHwRaster` configured with `ZTestMode::LEqual` and `ZWriteEnabled(false)` (`shaders.cpp:1013-1014`).  `early_fragment_tests` shutdown in `vis_hw_raster_at.frag` brings depth test hardware to the  *after* step of the fragment shader – that is, **after** execution `atomicMax(visBuf64[...], packed)`. Since `zbuffer` already contains depth `drawHiZ` and non--VisBuffer geometry `vis_hw_raster_at.frag` on Vulkan **duty** bind `{zbuffer, Tempest::Readonly}` + `texelFetch` (by analogy with `vis_sw_raster.comp:100-104`) and discard the fragments closed in depth **up to** `atomicMax`.
- **Apple Metal (`!use64`, `VISBUF_ATT`):** `vis_hw_raster_at.frag` writes in `visIdTex_` (`R32U`) and `Depth32F` (`ZWriteEnabled(true)`, without SSBO `atomicMax`). On the Metal TBDR `discard_fragment()` normally cancels the recording of both color (`visIdTex_`) and depth (`Depth32F`), this eliminates the need for manual reading of `zbuffer` in a fragmented shader; you only need to check the compatibility of additional varyings (`uv`, `bucketId`, `color`) with stage-in/out limits and `textureMain[]` arguments in MSL.

### Files and symbols affected

- `OpenGothic/common/graphics/visualobjects.cpp` (`isVisBufferEligible`, `preFrameUpdateLevels`, `setInstanceShadowOnly`), `clusterpagepool.{h,cpp}`, `visbuffer.{h,cpp}`, `shaders.{h,cpp}`
- `OpenGothic/common/resources.cpp` (`implLoadMeshImpostor`, `implLoadMeshMain`), `OpenGothic/common/graphics/mesh/submesh/packedmesh.cpp`
- `OpenGothic/shader/CMakeLists.txt`, `OpenGothic/shader/materials/{vis_hw_raster.vert,vis_hw_raster.frag,vis_hiz_retest.comp,cluster_bvh_eval.comp,vis_resolve.frag,impostor.vert,impostor.frag}`
- `scripts/convert/convert.cpp` (`cook-tree-clod`), `scripts/content/impostor_bake.py` and tree-freshing

### Verification criteria and scenarios

- **Test environments:** `scripts/bench/perf-trees.bench` (`view-4`  `300 м`: disappearance of the `256M` surge triuges. and drop in frame time), `scripts/bench/perf-forest.bench`, `scripts/bench/perf-meadow.bench`;  **−0,3…0,6 ms** target wins in forests and nature `NEWWORLD`.
- **Contracts and visual acceptance:** `OPENGOTHIC_VISBUFFER_ATEST=1` vs `0` (`MAE ≤ 0,5/255` on bushes, ferns, fences and `BK_HASHED_ALPHA`), no false obscurity in 2-Pass Hi-Z with `BK_HASHED_ALPHA`, lack of popping and a jump in brightness on the threshold `.clod` v4 impostore (hitting clip and flyby new-wood); `gothic-mesh-impostor-test`, `gothic-mesh-impostor-test --gpu`, `gothic-cluster-lod-test`, `gothic-vsm-grid-test`.

---

## Verification, test benchs and acceptance criteria

### Stands and measurement teams (`scripts/bench/`)

Measurements for subsequent PR implementation run on `ryzen` / `dev-ubuntu` (`RTX 3080`, `2560×1440` Vulkan, via `scripts/bench.sh` / `scripts/gq`) with `OPENGOTHIC_GPU_PASSES=1` and `OPENGOTHIC_VSM_STATS=1` telemetry, as well as a control run on the MacBook (Apple Silicon Metal):

- `scripts/bench/highpoly-nanite.bench` (`view-1-closeup`, `view-2-flythrough`, `view-3-dense-city`) — checking for 1, 2, 3 Optimizations (including `OPENGOTHIC_DISPLACEMENT=1`) and 4;
- `scripts/bench/perf-harbour-night.bench`, `scripts/bench/perf-house-night.bench`, `scripts/bench/perf-market.bench` — city night scenes with flickering lamps and NPC for Optimization 2;
- `scripts/bench/perf-trees.bench` (`view-1..5`, native `2560×1440` + `1280×720→1440p` TAAU), `scripts/bench/perf-forest.bench`, `scripts/bench/perf-meadow.bench` – Checking 4 Optimizations and 5.

### Existing C++ / GPU contracts (`OpenGothic/tests/`)

- `gothic-cluster-lod-test` (`OpenGothic/tests/cluster_lod_test.cpp`)
- `gothic-vsm-grid-test` (`OpenGothic/tests/vsm_grid_test.cpp`)
- `gothic-mesh-impostor-test` and `gothic-mesh-impostor-test --gpu` (`OpenGothic/tests/mesh_impostor_test.cpp`)
- `gothic-fartiles-contract` (`OpenGothic/tests/fartiles_contract.cpp`)
- `gothic-platform-draw-test` (`OpenGothic/tests/platform_draw_test.cpp`)

### General acceptance criteria throughout the plan

1. **Visual parity:** `MAE ≤ 0,5/255` baseline path (`OFF`) on all target cameras; `0` seams at the junctions of 64 m landscape chamfers; `0` holes at the patch boundaries at `N ≤ 4` and `0` missing shadows from flickering lamps/moving NPC; lack of popping during the transition `.clod` v4 impostore and artifact `SpecularAA`/`AlphaTest` border `8×8` tiles.
2. **Confirmation of the budget GPU:** achieving the target winnings of all 5 points on RTX 3080 (Vulkan) and no regression to Apple Silicon Metal (`p99` frame and `VisBuffer`).
3. **Preservation of rolling flags and memory:** full performance of `OPENGOTHIC_VISBUFFER=0`, `OPENGOTHIC_DISPLACEMENT=0`, `OPENGOTHIC_VSM_CACHE=0`, `OPENGOTHIC_IMPOSTORS=0`, and new switches for each optimization, while retaining `ClusterPagePool` and textures within the `OPENGOTHIC_CLUSTER_POOL_MB=384` limit, and `OPENGOTHIC_TEXTURE_TARGET_MB`.
4. **Simulation invariant:** preservation 100 % bit parity 24h `npc-day-parity` (All changes remain in the layer `platform`).

---

## Plan and log

| Stage | Contents | Dependencies | Expected effect and gate |
|---|---|---|---|
| **5.1** | Optimization of 3 (`Multi-patch packing` 4× at `N ≤ 4` in `vis_disp_hw_raster.mesh` and `vsm_disp_raster.mesh`, **finished 5.1a**, PR #2122) + Optimization 2 (`VsmOmniCache` + persistent `pageData` and pass extra `vsmCacheCopy`, **finished 5.1b**) + offline conversion of tree species to `.clod` v4 with impostor atlases | Independent branches, starting parallel | `−1,5…2,0 мс` at `OPENGOTHIC_DISPLACEMENT=1` (`4 м`, confirmed **`−1,615 мс`**); in the city and at night: `VSM-rendering` **`2,05–7,59×`** faster (`−0,406…0,439 мс` `VSM Total` over `highpoly-nanite`, `−0,248…0,258 мс` in night harbour, `−0,31…0,43 мс` GPU P50); `MAE ≤ 0,004/255`, `+0 МиБ` VRAM, contract Metal + Vulkan |
| **5.2** | Optimization of 1 (translation of `T_LANDSCAPE` to `VisBuffer`: `.wcb` v7 → `ClusterPagePool` with Per-Chunk Material LUT, basket `TILE_LANDSCAPE`, `landscape_blend` + `grass_ground/track`, `pagedPullPosition` + `bvhLeavesGpu_` + VSM bit-scan, **finished**, opt-in `OPENGOTHIC_LANDSCAPE_VISBUFFER=1`) | Performed after 5.4 | On `OFF`: **`−0,296 мс`** (`−35,8 %`) in `VisBuffer-SW` (`pagedPullPosition`); on `ON` `base-g16` (`7,58M` triug.) `GBuffer −1,25 мс`, `VSM-dyn −0,10 мс`, `HiZ −0,06 мс`, `TOTAL_GPU +0,17 мс` ( `> 15M` triuge inflection point `default=0`); 0 sutures 64 m chancs; Metal + Vulkan PASS |
| **5.3** | Optimization of 5 (`AlphaTest` + `BK_HASHED_ALPHA` in `VisBuffer` +  `.clod` v4 integration   D6.6, **finished**, default ON; other 7 breeds are waiting for the original Blender models) | Performed after 5.2 | Forest `AlphaTest` (`1 024` firs): **`−1,57…2,82 мс`** (`−17,0 %` on `view-2`, `SumGeom −0,52…2,89 мс` on all 5 species); `view-4` (`300 м`) with a D6.6: **`16,08 → 7,57 мс`** (`2,12×`) on 45k and **`70,75 → 9,07 мс`** (`7,80×`, **`308,3M → 1,61M` trio.**) on 492M; Metal + Vulkan PASS |
| **5.4** | Optimization of 4 (Hierarchical `Tile-based Material Binning` `64×64 / 32×32 / 16×16` for `vis_resolve`: `vis_tile_classify.comp` + `vis_tile_quad.vert` + `VIS_RESOLVE_LIGHT` / `VIS_RESOLVE_HEAVY`, **finished before 5.2**, 4 baskets with reserve under `LANDSCAPE`/`ATEST`) | Completed to 5.2 (unloads `vis_resolve` before landscape transfer `AlphaTest`) | **`−43,5…44,6 %`** totally on `Classify+Resolve` (`−58…61 %` on `Resolve` in `view-2`/`view-3`, `0,05–0,06 мс` classifier);  TBDR render pass is saved Metal (`MAE=0`) |

### Log

- **2026-12-07 (post-plan PR #2116):** after the completion of the phase 0–4 NaniteGeometry and measurements in Phase reports 2–4 five-point the following render optimizations (`T_LANDSCAPE` and `AlphaTest` in `VisBuffer`, cache of static omni lamps VSM and pass extra `vsmCacheCopy`, multi-patch packing `vis_disp_hw_raster.mesh`, tile-based material binning `vis_resolve`, transferring other tree species to `.clod` v4 with imposters)  Vulkan and Apple Metal with dependency graph, 5.1–5.4 step order and acceptance criteria.
- **2026-12-07 (Stage 5.1a — Multi-patch packing 4 x at `N ≤ 4` in `vis_disp_hw_raster.mesh` and `vsm_disp_raster.mesh`, PR #2122):** A 3-cluster splitter (`vis_disp_split.comp`, `vsm_disp_split.comp`), packed `vis_disp_hw_raster_mp4.mesh` / `vsm_disp_raster_mp4.mesh` (`≤ 60` versh mesh shaders  `≤ 64` 64 stream group, 0 B extra VRAM for VSM) and switch `OPENGOTHIC_DISP_MULTIPATCH=1`. On `ryzen-win` RTX 3080 (`2560×1440`, `highpoly-nanite.bench`, `view-1-closeup` 4 m `OPENGOTHIC_DISPLACEMENT=1`): `VisBuffer-Disp-HW` accelerated to **`2,46×`** (**`2,720 → 1,105 мс`**, **`−1,615 мс`**), GPU Total **`11,456 → 10,140 мс`** (`P95 −1,513 мс`, **`+14,1 %` staff**), bitmap matching of paving stones and bricks (`0` discrepancies on the ×8 diff). On Apple M1 Pro Metal (`OPENGOTHIC_MS=1`): `gothic-mesh-impostor-test --gpu` (**`3 048` check-up**, `mp4NearMae=0`, `mp4MidMae=0`, `vsmMp4Mae=0`). [Phase report 5](../reports/engine/2026-12-07-nanite-phase5/README.md#step-51a--multi-patch-packing-4-at-n--4-in-vis_disp_hw_rastermesh-and-vsm_disp_rastermesh).
- **2026-12-07 (Stage 5.1b - Static cache omni-lamp VSM persistent `pageData`, PR #2125):** existing `staticPageData` (`8192×8192` D16, `+0 МиБ` VRAM) divided into `2 048` solar tiles `560` omni-slots (`80×4×4`, `96×2×2`, `384×1×1`) with `LightSource::shadowRange` (64 B)  `lightSpatialEpoch` and volatile bypass, `vsm_omni_cache_sync.comp` (LRU `age ≥ 2`), 1-step hysteresis `vsm_postprocess_omni.comp`,  `dirtyVsm.header.cachedBits[128]` and `vsm_page_prepare.comp` (bitmask complete cleaning and unnecessary skipping `vsmCacheCopy`). On `ryzen-win` RTX 3080 (`2560×1440`): `highpoly-nanite` `view-2`/`view-3` — `VSM-rendering` **`0,700 → 0,341 мс`** (`2,05×`) / **`0,915 → 0,442 мс`** (`2,07×`), `VSM Total` **`−0,439 / −0,406 мс`**, GPU Total **`−0,330 / −0,312 мс`** (`P95 −0,305 / −0,420 мс`); `perf-harbour-night` `view-2`/`view-4` — `VSM-rendering` **`7,59× / 6,51×`** faster, GPU Total **`−0,357 / −0,430 мс`** (`P95 −0,873 мс`);  `market-night` **`MAE = 0,00022/255`** (`100 %` hit on the installed camera), `harbour-night` **`MAE = 0,00416/255`** (`max = 1`); Metal `gothic-vsm-grid-test` (`79 114` proc.) + `gothic-mesh-impostor-test --gpu` (`3 050` proc.) PASS. [Phase report 5](../reports/engine/2026-12-07-nanite-phase5/README.md#step-51b---static-cache-omni-lamp-vsm-and-a-pass-vsmcachecopy--full-cleaning-pagedata).
- **2026-12-08 (Stage 5.4 - Hierarchical Tile-based Material Binning `64×64 / 32×32 / 16×16` for `vis_resolve`):** performed before 5.2 to eliminate the pressure of VGPR in the monolithic `vis_resolve.frag` and prepare 4 baskets (`LIGHT`, `HEAVY`, reserve for the `LANDSCAPE`/`ATEST`). Implemented `vis_tile_classify{64,32}.comp` (`16×16` WG with coalesced 4×4 subtiles passage `16×16` and Quad-Tree `64/32/16`, which reduced the diagonal overdrow from `25 %` to `3,1 %`),  `vis_tile_quad.vert` instantiated, facilitated `VIS_RESOLVE_LIGHT` permutation (without display, POM, anti-tyling, etc. projections, windows, foliage/krona /SSS and 13–15 slots) and a `OPENGOTHIC_VIS_TILE_BINNING=1` switch within a single render pass `GBuffer`. On `ryzen-win` RTX 3080 (`2560×1440`, `highpoly-nanite.bench`): `view-2-flythrough` — `Resolve` **`0,390 → 0,163 мс`** (`−58,2 %`, `Classify+Resolve −0,169 мс / −43,5 %`), `view-3-dense-city` — **`0,353 → 0,137 мс`** (`−61,2 %`, `Classify+Resolve −0,158 мс / −44,6 %`), parity `MAE = 0,057/255` (below its own noise `OFF1 vs OFF2 = 0,071/255`). On Apple M1 Pro Metal (`OPENGOTHIC_MS=1` and Q `=0`): `gothic-mesh-impostor-test --gpu` (**`3 051` check-up**, `pureLightMae=0`, `pureHeavyMae=0`, `mixedSwMae=0`, `max=0`). [Phase report 5](../reports/engine/2026-12-07-nanite-phase5/README.md#54-step--hierarchical-tile-based-material-binning-6464--3232--1616-vis_resolve).
- **2026-12-08 (5.2 – Transfer `T_LANDSCAPE` to `VisBuffer` + `pagedPullPosition` and VSM bit-scan, PR #2133):**  `.wcb v7` -connected landscape in `ClusterPagePool` via Per-Chunk Material LUT (`1 PagedInstance` per chunk `matLutGpu_`), 3 basket added `VIS_RESOLVE_LANDSCAPE` (only natural relief `landscape_blend` + `grass_ground/track` without `parallax`/`antitile`/`projection`,  `T_LANDSCAPE` architecture is in `VIS_RESOLVE_LIGHT`/`HEAVY`), exact order of `SpecularAA` to `grassGround`, threshold SW `≤ 12` px for landscape  `pagedPullPosition()` fast position decoder in `vis_hw_raster.vert` / `vis_sw_raster.comp`, `bvhLeavesGpu_` growth to `2M` leaves and bit scan VSM. On `ryzen-win` RTX 3080 (`2560×1440`):  `pagedPullPosition()` universal win on `OFF` — `VisBuffer-SW` **`0,827 → 0,531 мс`** (`−35,8 %`, `−0,296 мс` in `view-3`); at `OPENGOTHIC_LANDSCAPE_VISBUFFER=1` on `base-g16-m3` (`7,58M` triug.) `GBuffer −1,248 мс`, `VSM-dynamic-overlay −0,097 мс`, `HiZ −0,060 мс` at `TOTAL_GPU +0,174 мс`, `base-x1-m3` (`473K` triug.) `+0,156…0,497 мс` - by similar to the `OPENGOTHIC_DISPLACEMENT=0` flag left by `0` by default (opt-in under the tight remaster landscape `> 15M` triugue.). Parity: Metal `gothic-mesh-impostor-test --gpu` (`3 064` Prov., `hwVsLegacyMae=0,037`, `hwVsSwMae=0,023`, `tileBin MAE=0`), RTX 3080 `MAE = 0,169…0,521/255` (0 seams). [Phase report 5](../reports/engine/2026-12-07-nanite-phase5/README.md#52---transfer-t_landscape-to-visbuffer-wcb-v7--clusterpagepool-per-chunk-material-lut-tile_landscape-basket-and-pagedpullposition).
- **2026-12-08 (Stage 5.3 — `AlphaTest` + `BK_HASHED_ALPHA` in `VisBuffer` and `.clod` v4  D6.6 Impostor – 5 Phase Completed):**  `BK2_ALPHA_TEST = 0x200u` flag added, `visDrawIndirect` (`48` uint) and `visIndexLists` (`6×` `AT1`/`AT2`) with combination Pass-1 and Pass-2 disoccluded clusters added 6 SPIR-V variant `vis_hw_raster_at*` late post-Hi-Z passageway `VisBuffer::rasterizeAlphaTest()` (strictly after both `buildHiZ`free of pollution `hiz.hiZ`/`prevHiZ_`;  Vulkan — readonly `zbuffer` to `atomicMax(visBuf64)`,  Metal — `visDepth32` + Disability `visSwId32=0u`; in `vis_resolve.frag` - bit of clue `ATEST` `4/255`; switch `OPENGOTHIC_VISBUFFER_ATEST=1`, default ON). V `VisualObjects` integrated threshold switching `.clod` v4 ↔  D6.6 imposter (including `AlphaTest` trees) via `setInstanceShadowOnly()` without any extra `setImpostorShadow`. On `ryzen-win` RTX 3080 (`2560×1440`, `perf-trees.bench`, `1 024` firs) `AlphaTest` in `VisBuffer` accelerated `SumGeom` on all 5 species (`−0,52…2,89 мс`), GPU P50 **`−2,82 мс` (`−17,0 %`)** on `view-2`, **`−1,63 мс`** on `view-3`, **`−1,85 мс`** on `view-4` and **`−1,57 мс`** (`P95 −2,90 мс`) on `view-5` (empty queue `7 мкс`); connecting the D6.6 imposter to `view-4` (`300 м`) reduced the **`16,08 → 7,57 мс`** (`2,12×`, `34,8M → 1,61M` ) triuge 45k-`AlphaTest` forest and **`70,75 → 9,07 мс`** (**`7,80×`**, **`308,3M → 1,61M` triug, `191×` less**) on 492M-lease `fir-a.firg`. Parity Metal `gothic-mesh-impostor-test --gpu` (`3 077` prov `OPENGOTHIC_MS=1` and `=0`, `AlphaTest MAE ≤ 0,00014/255 max=1`, `.clod v4 ↔ imp nearVsBackMae=0,111`), RTX 3080 `far-300` `ATEST MAE=0,157/255`, `IMP MAE=0,339/255`.  7 tree species (`docs/trees-nanite-plan.md`) awaits the availability of the original Blender models. [Phase report 5](../reports/engine/2026-12-07-nanite-phase5/README.md#step-53--alphatest--bk_hashed_alpha-in-visbuffer-and--clod-v4-integration---impostor-d66).
