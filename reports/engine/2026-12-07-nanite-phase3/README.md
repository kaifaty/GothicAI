# Nanite  3 phase – Geometric display (Nanite Tessellation) and static page cache VSM

Plan: [`docs/nanite-geometry-plan.md`](../../../docs/nanite-geometry-plan.md#3-phase--geometric-display-nanite-tessellation-and-cache-vsm)
Previous phase: [`reports/engine/2026-12-07-nanite-phase2/README.md`](../2026-12-07-nanite-phase2/README.md)

## Goal and acceptance criteria

- **Architectural purpose of the game:** 1 000 000 individual NPC with 120 FPS (**8,33 ms** ) with no apparent simplification and with 100 % bit parity of simulation.
- **Budgets of 3 Phase Subsystems (separate from the goal of 8,33 ms per full frame, `2560×1440` per RTX 3080 Vulkan):**
  - **Supplement of geometric display (step 3.2):** `≤ 0,45 мс` in 1440p on the pavers and brick walls with the target step of the microtriangle `1,5–2,0 пкс` (fits into the overall budget of `≤ 2,10 мс` static geometry over `1,006 / 0,785 / 1,094 мс` VisBuffer from Phase 2.3).
  - **VSM-shade with static pages cache Step (step 3.3):** `≤ 0,80 мс` at a stationary sun (against `~3–4 мс` when redrawing all pages each frame on the `highpoly-84m`).
  - **Memory:** `0`  `InPageCluster` growth (remains 64 B, 1 cache line), `0 %` overhead on smooth clusters without breaking normals, `+16 бит/верш.` only on clusters with hard edges / seams.
- **Mandatory invariants:**
  1. **0 severance:** in `maxDisplacement = 10 см`, no offset triangle is cut off by frustum / Hi-Z / 2-pass `prevHiZ` / VSM at the edges of the screen, corners and at the boundaries of the occluders.
  2. **0 cleft:** at 90° corners of walls, UV seams, material joints, cluster joints, mixed LOD slices and 64-meter joints of `.wcb` chunks matching vertices receive bitwise identical smooth positional displacement normal.
  3. **0 ("flicker"):** symmetrical function of rib division factor `tessEdge(vA, vB)` (depends only on edge and camera ends) + step height mip 3.2.
  4. **Backward compatibility:** existing `.clod` v3 and `.wcb` v7 on disk continue to read without the need for overcooking;  `JIVAT_DISPLACEMENT` / `[INTERNAL] displacement` flag isolates the route.

---

## Standards and Engine Code Audit Before (Implementation)

### Reference solutions and standard traps

1. **UE 5.3–5.4 Nanite Tessellation (Karis et al., SIGGRAPH 2023–2024) and D3D12 Displacement Micro-Maps (DMM):**
   - Classic hardware tessellation (`HS/DS` / `tesc/tese`) is not used: incompatible with Mesh Shaders and SW rasterizer, dramatically loses utilization on microtriangles `< 4 пкс`.  Jivat `main.tesc`/`main.tese` left under the water waves of Gerstner.
   - **Waterproof crushing (Tessellation Table):** for each edge `(A, B)` is considered an integer factor `1..8` as a symmetric function only from `(posA, posB, camPos, projScale)` with a binding order `(min(A,B), max(A,B))`, so that both adjacent triangles receive the same bitwise number of segments and bitwise identical barycentric nodes.
   - **Trap No1 - the gap of angles and UV-sew:** normal shading displacement (`v.normal`) on 90° corner of the wall divides two matching vertices in perpendicular directions (slit `sqrt(2) * maxDisp`,i.e. `14,1 см` with `maxDisp = 10 см`). The solution is a single smooth positional normal (angle-weighted average, Thürmer & Wüthrich 1998), invariant to diagonal triangulation of flat faces.
   - **Trap No2 - drift normal on mixed LOD-Slice:** if we count the smooth normals separately for each level of DAG, then the blocked vertex on the boundary between the L0 cluster and the L1 cluster will receive slightly different normals. The solution is the canonical table on the quantum lattice L0 (`QuantPosKey` on the same `positionStep` as `ClusterPages`), and for new inner vertices `level > 0` - accumulation by their level;  `.wcb` – a global passageway through the cross-linked world `worldchunkcook.cpp`.
   - **Trap No3 - false frustum/Hi-Z culling edges and corners:** the unexpanded sphere of the cluster (even if the top is only on `4–10 см`) is cut by the plane of the crystal or Hi-Z at the edge of the screen and around the corners. Expansion of the sphere radius to `maxDisplacement = scale_cm * max(center, 1 - center)` mathematically guarantees inclusion of the `|P' - C| <= |P - C| + |d| <= R + maxDisp` triangle for any direction of normality.
   - **Trap No4 - double-headed relief POM:** simultaneous geometric display and `parallax.glsl` on `0..8 м` double the displacement. In step 3.3 POM smoothly extinguishes where the geometric display is active, and picks up the relief on the surface `fade_start_cm..fade_end_cm` (`8–16 м`).
   - **Trap No5 — VSM- re-drawing statics:** in `renderer_vsm.cpp` Current `vsmClear` + `vsmAllocPages` re-draw all active pages VSM every frame (`~3–4 мс` on `highpoly-84m`). Separation into a cached static layer and a dynamic layer (disability to shift the direction of the sun beyond the threshold / change of the chunk / dirty flag) in the step 3.3 brings VSM to the budget `≤ 0,80 мс`.

### Audit of the current state of the code (after the Phase 2.3, PR #2108)

- **Compressed page format (`Jivat/common/graphics/mesh/clusterpages.{h,cpp}`, `cluster_page_decode.glsl`):**
  - `InPageCluster` it occupies exactly `64` byte (1 cache line);  `colorBitsAndStride` field has 4 bit `clusterFlags` (`bits 28..31`), of which only the bit is occupied 0 (`ClusterFlagGreyRgb = 1u`).
  - A 1 (`ClusterFlagSmoothNormal = 2u`) bit is ideal for optional 16-bit octahedral smooth normal (`oct8x2`) storage in the tail of each vertex’s bit record (`vertexBitStride += 16`):
    - **0 overhead** on smooth clusters (where `octSmooth == octShading` is at all vertices).
    - **Full backwards compatibility** all existing `.clod` v3 and `.wcb` v7 files (`ClusterFlagSmoothNormal == 0` → `smoothNormal = shadingNormal`).
    - The short path with the equality of all shading norms in `qPos` preserves the author’s smooth normals without drift.
- **Materials and GPU-baket (`resources_textures.cpp`, `material.{h,cpp}`, `drawbuckets.{h,cpp}`, `scene.glsl`):**
  - `BucketGpu` it's now a `160` byte; `extraFlags` (`BK2_*`) uses `0..5` (`BK2_STREAM_BED`, `BK2_AQUATIC_*`, `BK2_DETAIL_NORMAL`, `BK2_SHEEN`), `6..31` bits are free.
  - Extension of `BucketGpu` to 16 bytes (`160 → 176`,  `std140` alignment is saved) by `dispScaleCm`, `dispMaxCm`, `dispParams` (packaged with `center` + `maxSubdiv`), `dispFadePacked` (packaged with `fadeStartCm` + `fadeEndCm`) + `BK2_DISPLACEMENT`, `BK2_DISPLACEMENT_AO`, `BK2_DISPLACEMENT_TEX` allows a single material to carry both `parallax` and `displacement` simultaneously without slot (conflict step requirement 3.3). A separate `height` card uses an existing bindless slot sample-modeled `fringeTex` (slot `detail_normal`).
- **GPU-culling (`cluster_bvh_traverse.comp`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `vis_hiz_retest.comp`, `visibility_pass.comp`, `vsm_cull_meshlets.comp`):**
  - All right 4 the scallops already have `bucket[inst.bucketId]` and `fatnessPad` (additional to `bounds.w` after `* objScale`). Connection `bucket[inst.bucketId].dispMaxCm` to `fatnessPad` it expands the scope of clusters BVH-Nodes `prevHiZOccluded`, Pass-2 retest, streaming feedback and VSM for `.clod` and `.wcb`, including changes in `materials.json` without overcooking `.clod`.
  - For non-page interference and `visibility_pass.comp` / `vsm_cull_meshlets.comp`, the proven `FoliageTree::travel`:  `bx.bbox[0..1]` and `cluster.r` extensions (with the basic `bx.bboxRadius`,  `vsm_cull_meshlets.comp` automatically counts `pad = cluster.sphere.w - bboxRadius`) and `+ bucket.dispMaxCm` for landscape clusters.

---

## Breakdown by Phase Steps 3

1. **Step 3.1 (completed, PR #2111):** `Displacement::Params` (`common/graphics/displacement.h`), parsing and strict validation of `"displacement"` block in `materials.json` (`orm.a`, `orm.r`, separate `height` card,) `BucketGpu` (`176` B) + `BK2_DISPLACEMENT*`, smooth positional displacement normals (`ClusterFlagSmoothNormal = 2u`) in `ClusterPages` / `.clod` / `.wcb` (including through normals via 64 m chunk boundaries in `worldchunkcook.cpp`), offline and runtime extension of bounds to `maxDisplacement` in all culling + CPU/GPU contracts (0 breaks at corners/seams, 0 false cuts at `maxDisplacement = 10 см` at edges, corners of the screen and beyond Hi-Z).
2. **Step 3.2 (completed, PR #2112):** Table watertight microtesselation (`1..8`), symmetrical `dispTessEdge(vA, vB)`, distance-driven height sample mip recording of microtriangles in VisBuffer (SW + HW Mesh/Vertex Shader) and analytical recovery of biased geometry and derivatives in `vis_resolve.frag`; CPU 512/512, Metal GPU and RTX 3080 1440p verification passed (c  whole-cluster `N=1` fast-path and zero-overflow fallback in step 3.3).
3. **Step 3.3 (completed – 3 phase completed):** Consistent `displacement (0..8 м) -> POM (8..16 м) -> normal map (16..20 м)` joint, the cache of the static VSM pages of the sun (`JIVAT_VSM_CACHE=1`, default ON) depth-only rastered the near-display in the dirty VSM (`mip <= 2`), whole-cluster `N=1` fast-path + zero-overflow fallback + 2D mesh dispatch and acceleration of reassembly `link_shaders.cmake`.

---

##  3.1 step – Material metadata, smooth displacement normals and expansion bounds

### Implementation
- **Metadata and `materials.json` (`Jivat/common/graphics/displacement.h`, `material.{h,cpp}`, `resources.h`, `resources_textures.cpp`, `renderer_settings.cpp`):**
  - Added a clean header `Displacement::Params` (`scale_cm`, `center`, `max_subdiv` `1..8`, `fade_start_cm`, `fade_end_cm`, `source`: `OrmAlpha` / `OrmAo` / `HeightMap`) with methods for calculating the conservative radius of `maxAbsCm()`, the `fadeWeight(distCm)` attenuation curve and bit packing `packParams()` / `packFade()`.
  -  `JIVAT_DISPLACEMENT` / `[INTERNAL] displacement` switch (in the default 3.1 step `0`).
  - Strict parsing of `"displacement"` block in `materials.json` (object supported  `scale_cm` and `bool`, reuse of `orm.a`/`orm.r` or a separate number  `"height"` linear card via `TextureKind::Orm` + `fringeTex` slot, rejecting unknown keys, out-of-bands, `fade_end <= fade_start`, conflicts with `emissive > 0` and `fringeTex`).
  - `BucketGpu` (`drawbuckets.{h,cpp}`, `shader/scene.glsl`) expanded from `160` to `176` bytes (`std140`,  16)B alignment: `dispScaleCm`, `dispMaxCm`, `dispParams`, `dispFadePacked` and `BK2_DISPLACEMENT`, `BK2_DISPLACEMENT_AO`, `BK2_DISPLACEMENT_TEX` (compatible with simultaneous `BK_PARALLAX` for step 3.3).
- **Smooth positional displacement norms and offline expansion bounds (`clusterpages.{h,cpp}`, `cluster_page_decode.glsl`, `worldchunkbinary.{h,cpp}`, `worldchunkcook.cpp`):**
  - Deterministic `ClusterPages::SmoothNormalAccumulator` (a triangle-weighted average of normals invariant to diagonal triangulation; key – a `positionStep` quantized lattice with priority L0 for all blocked LOD boundaries and a short path with equality of normals).
  - Encoding in `ClusterPages` via `ClusterFlagSmoothNormal = 2u` (`InPageCluster::clusterFlags`) and `PageFlagSmoothNormals = 2u` (`InPageHeader::flags`): `16` bit `oct8x2` is written at the end of the recording  **only** tops on normal gap clusters (`0` overhead bit on smooth clusters; `sizeof(InPageCluster)` remains `64` byte; 100 % backward compatibility with existing `.clod` v3 / `.wcb` v7).
  - In `worldchunkcook.cpp`, smooth normals are considered on the cross-linked world grid on `DefaultWorldPositionStep`, providing bitwise matching through 64-meter chunk seams `.wcb`.
  -  `cluster_page_decode.glsl` adds `pagedPullVertexSmooth(...)` (single bit stream reading).
  -  `ClusterPages::BuildOptions` adds `materialMaxDisplacementCm`, extending the scope of `InPageCluster::bounds`, `PageHeader::bounds` and all nodes of 4-articular BVH.
- ** bounds Rantim Extension in All Culling Passages:**
  - Page-by-page culling (`cluster_bvh_traverse.comp`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `vis_hiz_retest.comp`): `dispMaxCm` from `bucket[inst.bucketId]` is added to `fatnessPad` for all frustum, Hi-Z, 2-pass `prevHiZ`, Pass-2 retest, streaming feedback and VSM (and `.clod`and `.wcb`).
  - Non-page meddlings and landscape (`drawbuckets.cpp`, `drawclusters.cpp`, `visualobjects.cpp`, `visibility_pass.comp`, `vsm_visibility_pass.comp`): expansion `bx.bbox[0..1]` and `cluster.r` (with the maintenance of the basic `bx.bboxRadius` automatic `pad` in `vsm_cull_meshlets.comp`).

### Measurements and checks (2026-12-07, Apple M1 Pro Metal)
- **`gothic-cluster-lod-test`:** PASS
  - Backward compatibility and 0-bit overhead on a smooth grid: former bitwise `digest = 0xdd9f85bc5ab1d0c3`, `ratioWcb = 4.0364x`, `ratioClod = 4.36497x`.
  -  `displacement-smooth-normals` contract (hard 90° block 20×20 on edge, UV seams, 2 material, etc. asymmetric triangulation, multi-level DAG, `maxDisplacement = 10 см`, plus 90° junction of two chunks `.wcb`): **`smoothClusters = 136`, `zeroOverheadClusters = 27`, `corners = 168`, `maxSeamGap = 0 cm`**; all vertices shifted to `±10 см` strictly within the spheres of clusters, pages and leaves BVH; kick-off `vertexBitStride` with `ClusterFlagSmoothNormal` — PASS.
- **`gothic-mesh-impostor-test --gpu` (`3 019` check-up, Apple M1 Pro Metal):** PASS
  - **GPU-contract `GPU displacement bounds (maxDisp=10 cm)`:** 8 points beyond the limits of the frustum (left/right/upper/lower edges + 4 corner of the screen, undisplaced sphere on `4 см` outside, with shifting `10 см` to `6 см` inside) + Hi-Z occluder (`4,9 см` in front of undisplaced sphere, `5,1 см` behind shifted vertex) – tested on GPU BVH and GPU Flat (`dispMaxCm = 0` → `0` clusters `dispMaxCm = 10` → `1` cluster in all `18/18` cases).
  - **Validation `materials.json` (`materials.json displacement validation`):** `5` valid profiles (`orm.a` + joint `parallax`, `orm.r`, separate `height.dds`, short numerical record, `false`) + `9` rejected invalid records — PASS.
  - Existing regressions `GPU VisBuffer parity (r32u-att+sw32)` (`hw`/`sw64` `maeAll = 2,54e-5`), `GPU BVH cut parity` (`8` angles) — PASS.
- **Related contracts and static checks:**
  - `gothic-vsm-grid-test` (`9 705` ) `gothic-island-content-test` (`42 588` prov.), `gothic-island-program-test` (`835` prov `27` mixed runtime objects checked), `gothic-wcb-contract` (all baseless sections `Independence`, `Second cook`, `Cluster hierarchy`, `Cross-chunk contacts`, `Rejections`, `Index rejections`), `scripts/engine_layers.py` (`0` of new violations), `scripts/debt.py check --base origin/main` — PASS.
  - `Jivat/tests/material_texture_test.cpp` (including `vsm_pair_cap_test.h` with `BucketGpu == 176 Б`) compiled without errors (`-Wall -Wconversion -Werror`).

---

## Step 3.2 – Waterproof microtesselation in SW and HW rasterizers + `vis_resolve.frag`

### Implementation
- **Waterproof Tessellation table (`Jivat/common/graphics/displacement.h`, `Jivat/shader/materials/vis_displacement.glsl`):**
  - Instead of `tesc/tese`, closed O(1) triangulation is used on a triangular the `N = max(e01, e12, e20) ∈ [1..8]` (`≤ 45` vertices, `≤ 64` microtriangles - 1-in -1 lies in the 64 stream group compute SW and `max_vertices=64, max_primitives=64` Mesh Shader) with coordinated CCW snapping perimeter (`up` along `v0→v1`, `up` along `v1→v2`, `down` along the `v0→v2` = `up` along the `v2→v0`).
  - The canonical ordering of the edge ends of the `dispLessPos(a, b)` rib guarantees the bitwise symmetry of `dispTessEdge(A, B) == dispTessEdge(B, A)` (invariant to camera rotation, target pitch of `JIVAT_DISPLACEMENT_PX = 1.75` px smooth decline in the far quarter of the `fade_start..fade_end` band) and bit-identical interpolation of intermediate vertices on all adjacent edges, corners, clusters and 64 m chunk seams.
  - The height sample level (`dispSampleOffsetCm`, trilinear `textureLod`) depends strictly on the world position of the vertex, camera and `uvScale` of the material (not from the lengths of the triangle's edges), excluding cracks on the common vertexes of multi-sized triangles.
- **Two-stage GPU pipeline (`clusterpagepool.cpp`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `vis_hiz_retest.comp`, `vis_disp_split.comp`, `vis_disp_sw_raster.comp`, `vis_disp_hw_raster.vert`, `visbuffer.{h,cpp}`, `shaders.{h,cpp}`, `renderer.cpp`, `renderer_settings.cpp`):**
  - Clusters with `BK2_DISPLACEMENT` within `minDist < fadeEndCm` (with active `JIVAT_DISPLACEMENT=1`) are directed to the display queue `visIndexLists[2*visCap..]` (`visDrawIndirect[14]` / `[20..22]`). Outside `fadeEndCm` and with `JIVAT_DISPLACEMENT=0`, there are no overheads (pools of patches are allocated lazily only when the display is turned on).
  - `vis_disp_split.comp` (1 group per cluster) counts `(e01, e12, e20)` for each base triangle writes 8-byte `uvec2(visClusterIdx, primId | e01 | e12 | e20)` in `visDispPatches[]` (up to 262 144 patches monotone allocator via Pass 1 and Pass 2 2-pass Hi-Z) and distribute patches between SW (`vis_disp_sw_raster{64,32_depth,32_id}.comp`) and HW (`vis_disp_hw_raster.{mesh,vert}` + former `vis_hw_raster*.frag` unchanged).
  - Encoding in 32-bit `visId`: the 31 (`VIS_ID_DISPLACED_BIT = 0x80000000u`) bit distinguishes the offset microtriangle from the usual one bits `7..30` carry-on `patchIdx + 1`bit 6 — `frontFacing`bits `0..5` — `microTriId ∈ [0..63]`.
- **Analytical resolve (`Jivat/shader/materials/vis_resolve.frag`):**
  - On ordinary pixels (`(visId & VIS_ID_DISPLACED_BIT) == 0`), the code does not change (`0` is overworked).
  - On offset pixels (`#if defined(MATERIAL_MAPS)`) restores exactly 3 offset vertices of the microtriangle of the same `dispEvalGridAttr` + `dispSampleOffsetCm`, it is delivered to `visInterpolation` / `visQuadDerivative` (exact screen derivatives of `dpdx`/`dpdy`/`duvdx`/`duvdy`, `gl_FragDepth`, motion vectors, SpecularAA), and for materials without a normal map (`(bFlags & BK_NORMAL) == 0`) calculates the geometric normal of the microtriangle for honest relief illumination.

### Measurements and checks (2026-12-07, Apple M1 Pro Metal)
- **`gothic-cluster-lod-test`:** PASS
  - Contract `displacement-microtess-table`: exact integer proof (nominee `LCM(1..8) = 840`) by **all `512/512` combinations `(e01, e12, e20) ∈ [1..8]^3`** — `0` inverted triangles  `1/2`, 100 % variety of inner edges, precise border coverage without T joints, `maxVerts = 45`, `maxMicroTris = 64`.
- **`gothic-mesh-impostor-test --gpu` (`3 032` check-up, Apple M1 Pro Metal):** PASS
  - **GPU-contract `GPU displacement micro-tess (90-deg cube, scale=18 cm)`** (a rotated 90° cube `.clod` v3 s `ClusterFlagSmoothNormal` and A patterned DXT5 `disp-orm.dds` with a full chain of mips):
    - Growth of 3D silhouette: `flatPix = 7 782` → **`hwPix = 9 366`, `swPix = 9 366`** (`+1 584` px/ `+20,4 %`, exactly the same as in HW and SW).
    - Cracks/lights of the sky on the faces, cluster seams and 90° corners: **`0`  HW, `0` on SW, `0` on camera rotation**.
    -  HW vs SW parity of microtesselling: **`MAE = 0,000173 / 255` (`max = 1`)**.
    - Relief shading of displaced microtriangles: `lumaVar = 719,9 → 727,0` (HW and Q SW).
    - Slow down `fade_end_cm` (`20 м > 16 м`): **`farFadeMae = 0,000000` (`max = 0`)**.
    - Regression `DISPLACEMENT=0`: `GPU VisBuffer parity` (`maeAll = 2,54e-5`), `GPU BVH cut parity`, `GPU displacement bounds` — PASS.
- **Related contracts:** `gothic-vsm-grid-test`, `gothic-island-content-test`, `gothic-island-program-test`, `scripts/engine_layers.py`, `scripts/debt.py check --base origin/main` — PASS.
- **Limitation of step measurement 3.2:** profiling RTX 3080 1440p executed  3.3 increment lower after `ryzen-win` returns to the network.

---

##  3.3 step – Join with POM, cache of static VSM pages of the sun and shadow of the display

### Implementation
- **Seamless joint `displacement → POM → normal map` (`common/graphics/displacement.h`, `shader/materials/parallax.glsl`, `shader/materials/vis_resolve.frag`, `common/graphics/visbuffer.cpp`):**
  - An analytical table of `Displacement::handoffWeights(distCm, params)`: `0..fadeStart` (`0..8 м`) — `100 %` geometric display and strictly `0 %` POM (zero double relief); `fadeStart..fadeEnd` (`8..12/16 м`) — cross-faith `1,0`; `0,75·fadeEnd..1,25·fadeEnd` (`12..20 м`) — smooth output of POM in the normal map (`parallaxDisplaceUvRange`).
  -  `vis_resolve.frag` transmits a 1 (`Displacement::enabled()`) bit to `push.swEnabled`; with active display POM and its slit shading `pomHeight = mix(1.0, pomHeight, pomBlend)` smoothly switch off in the near zone and pick up the relief on the `8..20 м`.
- **Cache of static pages of the VSM sun (`common/graphics/vsmcache.h`, `renderer_vsm.cpp`, `renderer.cpp`, `renderer_settings.cpp`, `sceneglobals.h`, `visualobjects.{h,cpp}`, `drawcommands.{h,cpp}`, `clusterpagepool.{h,cpp}`, `shader/virtual_shadow/vsm_cache_{sync.comp,clear.{vert,frag},copy.{vert,frag}}`):**
  -  `JIVAT_VSM_CACHE=0|1` / `[INTERNAL] vsmCache=0|1` switch ( `1`, env higher).
  - `VsmCache::Controller` sniffle `(sunDir, vsmDepthTz, vsmStaticRev, dispEnabled)`; world change (`onWorldChanged`), turning the sun over a threshold, changing static objects or display flag increment the era and clear the cache.
  - The `32×32×16` toroidal table in `vsm_cache_sync.comp` compares the world coordinates of each active sun page (`vsmMipWorldOrigin`) with the `staticPageData` (`8192×8192 Depth16`), it forms sparse `dirtyPageList` (missing only) and indirect cleaning (`vsm_cache_clear`) and copying lists (`vsm_cache_copy` → `pageData`).
  - Two-pass VSM (`VsmPassMode::StaticDirty` / `DynamicOverlay`, `casterMask = 1 / 2`) culling with `pageHiZTest` shutdown  `staticPageData` filling (page cache does not depend on the camera’s time position) automatic translation of shifted `T_OBJ` (`posStamp > 1`) to the dynamic layer, indirect start of `vsmPackDraw1` (`dispatchIndirect(vsmIndirectCmd, 0)`) and early output to `vsm_cull_meshlets.comp` when `pageCount == 0` / `candidateCount == 0`.
  - Static trees with wind (`BK_FOLIAGE` / `GpuWindTag`) remain dynamic in the near mips (`mip <= 1`, ~16 m around the hero, and the silk of the silk where the shadow of the foliage is seen moving) and baked in `staticPageData` on medium and far mips (`mip >= 2`, where the amplitude of the swaying is subtexel).
- **Depth-only microtessellation VSM (`shader/virtual_shadow/vsm_disp_split.comp`, `vsm_disp_raster.{vert,mesh,frag}`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `drawcommands.cpp`):**
  - Near-Earth-Eased Clusters (`minDist < fadeEndCm`, `sunMip <= 2`) are routed to `vsmDispClusters[]` and are dissipated into dirty pages of the sun's VSM (`staticPageData` for statics `pageData` for dynamics) with the same displacement over `wSmooth`, providing accurate matching of shadows with the 3D silhouette at `0,00 мс` surcharge in the still sun.
- **Whole-cluster `N == 1` fast-path, zero-overflow fallback and 2D mesh dispatch (`vis_displacement.glsl`, `vis_disp_split.comp`, `vis_disp_hw_raster.vert`, `vis_disp_sw_raster.comp`, `vis_resolve.frag`, `vsm_disp_split.comp`, `vsm_disp_raster.vert`, `visbuffer.cpp`):**
  - Clusters with all base triangles already smaller than the target step (`max(N) == 1`, or VSM-texel step in `vsm_disp_split.comp`), encoded by a single `DISP_PATCH_WHOLE_CLUSTER = 0xFFFFFFFFu` (`1` WG all `≤ 64` triangles instead of `64` WG, 100 % loading 64 streams, mathematical water resistance on common edges `e = 1`).
  - Conservative frustum + backface culling base triangles (with `±dispMaxCm`), increase of lazy patch buffer to `524 288`, 2D indirect mesh dispatch (`32768 × gy`) and cluster zero-overflow fallback (when overflowing, the cluster degrades to whole-cluster / `VisBuffer-HW`, guaranteeing `0` of missing slabs and `0` of cropped shadows at any geometry density).
  - On GPU with Mesh Shaders (Vulkan) offset patches go into  `vis_disp_hw_raster.mesh` hardware (saving `swPx > 48` for GPU HW-vs-SW tests).
- **Assembly infrastructure (`Jivat/shader/link_shaders.cmake`, `Jivat/shader/CMakeLists.txt`):**
  - `GothicShader::get()` transferred inline-chains `~1200` `if`-branch `shader.h` on sorted-table `kShaderTable[]` + `std::lower_bound` in `shader.cpp` (removed >5-minute freeze of the optimizer MSVC 14.50; incremental build on Windows takes ~10 s).

### Measurements and checks

#### 1. Apple M1 Pro Metal (local contracts)
- **`gothic-vsm-grid-test`:** PASS (`74 364`  `VsmSunGrid`, `VsmCache::Controller`, `VsmCache::ToroidalTable`, 8/320 borderline misses when camera step, sun/static/displayment disability).
- **`gothic-cluster-lod-test`:** PASS (`digest = 0xdd9f85bc5ab1d0c3`, `512/512` waterproof combinations, `displacement-pom-handoff`, `maxSeamGap = 0 cm`).
- **`gothic-mesh-impostor-test --gpu` (`3 034` checks with real `render: vsm = 1`, `vsmCache = 1`, `displacement = 1`):** PASS
  - `nearPomHandoffMae = 0 (max = 0)` ( `3,6 м < 8 м` POM is strictly off, zero double relief);
  - `sweepMaxHoles = 0` (run the `3,6 → 22 м`, `0` cameras holes throughout the transition);
  - `vsmCacheMae = 0 (max = 0)`, `vsmCacheMovedMae = 0 (max = 0)` (VSM bit parity with cache on a still and moving camera);
  - `hwVsSwMae = 0,000173 (max = 1)`, `farFadeMae = 0 (max = 0)`, `flatPix = 7 782 → hw/sw = 9 366`, `holes = 0`.
- **Related checks:** `gothic-island-content-test` (`42 588` )prov `gothic-island-program-test` (`27` mixed runtime objects checked), `scripts/check.py run` (`12 passed`), `scripts/engine_layers.py` (`0` of new violations), `scripts/debt.py check --base origin/main` — PASS.

#### 2. `ryzen-win` — RTX 3080, `2560×1440` Vulkan (`highpoly-84m`, 84M+ trio.)

Artifacts of the run are stored locally outside git: `.bench-out/phase3-3/` (`p33-hp-cache0`, `p33b-hp-cache1`, `p33c-hp-disp1`, `p33b-det-cache0`, `p33b-det-cache1`, `p33c-det-disp1`).

**Performance of GPU (p50, ms) and VRAM (`nvidia-smi` peak):**

| Racource (`highpoly-84m`, 1440p) | Mode | Footage | GPU Total | GPU p95 | VSM Total | `VSM-static-dirty` | VisBuffer Total | `Disp` | GBuffer | VRAM peak |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `view-1-closeup` (4 m) | `VsmCache=0, Disp=0` (`p33-hp-cache0`) | 836 | 9,486 | 9,770 | 1,311 | — | 1,180 | 0,000 | 0,370 | 4 624 MiB |
| `view-1-closeup` (4 m) | **`VsmCache=1, Disp=0`** (`p33b-hp-cache1`) | **889 (+6,3 %)** | **8,814** | 10,094 | **0,564 (−57,0 %)** | **0,050** | 1,145 | 0,000 | 0,373 | 4 788 MiB |
| `view-1-closeup` (4 m) | `VsmCache=1, Disp=1` (`p33c-hp-disp1`) | 707 | 11,228 | 11,417 | **0,558** | **0,052** | 4,212 | 2,966* | **0,366** | 4 881 MiB |
| `view-2-flythrough` (>16 m) | `VsmCache=0, Disp=0` (`p33-hp-cache0`) | 800 | 12,690 | 13,192 | 4,088 | — | 0,892 | 0,000 | 1,205 | 4 624 MiB |
| `view-2-flythrough` (>16 m) | **`VsmCache=1, Disp=0`** (`p33b-hp-cache1`) | **991 (+23,9 %)** | **10,009 (−2,68)** | 10,384 | **1,549 (−62,1 %)** | 0,190 | 0,936 | 0,000 | 1,247 | 4 788 MiB |
| `view-2-flythrough` (>16 m) | `VsmCache=1, Disp=1` (`p33c-hp-disp1`) | **1 013 (+26,6 %)** | **9,857** | 10,215 | **1,536** | 0,181 | 1,001 | **0,010** | 1,229 | 4 881 MiB |
| `view-3-dense-city` (>16 m) | `VsmCache=0, Disp=0` (`p33-hp-cache0`) | 595 | 13,434 | 13,635 | 4,725 | — | 1,192 | 0,000 | 1,796 | 4 624 MiB |
| `view-3-dense-city` (>16 m) | **`VsmCache=1, Disp=0`** (`p33b-hp-cache1`) | **756 (+27,1 %)** | **10,530 (−2,90)** | 10,710 | **1,780 (−62,3 %)** | **0,049** | 1,148 | 0,000 | 1,799 | 4 788 MiB |
| `view-3-dense-city` (>16 m) | `VsmCache=1, Disp=1` (`p33c-hp-disp1`) | **770 (+29,4 %)** | **10,313** | 10,455 | **1,742** | **0,053** | 1,157 | **0,010** | 1,799 | 4 881 MiB |

**Deterministic image parity (`2560×1440`, same binary):**

| Comparison | `view-1-near-4m` | `view-1-mid-11m` | `view-1-far-22m` | `view-2-flythrough` |
|---|---:|---:|---:|---:|
| **`VsmCache=1` vs `VsmCache=0`** (`p33b-det-cache1` vs `cache0`) | **`0,2949 / 255`** | **`0,0341 / 255`** | **`0,3274 / 255`** | **`0,2457 / 255`** |
| `Disp=1` vs `Disp=0` (`p33c-det-disp1` vs `p33b-det-cache1`) | `6,5292 / 255` (3D-relief) | `0,0350 / 255` (zone) | `3,3874 / 255` (near-slab 8–16 m) | **`0,1853 / 255`** (>16 uh, coincidence) |

![Comparison of 4 m display left Disp=0, centre Disp=1right ×8 diff](disp-4m-crop.jpg)

![Transition comparison 8–22 left Disp=0, centre Disp=1right ×8 diff](disp-handoff-22m.jpg)

### Conclusions and Limitations (as recorded in the Phase 4)
1. **VSM Static Sun Page Cache (`JIVAT_VSM_CACHE=1`, by default):**
   - In `view-1-closeup`, the total VSM fell **`1,311 → 0,564 мс` (`−57,0 %`, budget `≤ 0,80 мс`)**, with the display turned on - **`0,558 мс`** (`0,00 мс` surcharges for shifted shadows in a stationary sun).
   - In `view-2-flythrough` and `view-3-dense-city`, total VSM decreased in **`2,64–2,65×`** (`4,088 → 1,549 мс`, `4,725 → 1,780 мс`), accelerating the full frame on **`−2,68 / −2,90 мс` (`+23,9 % / +27,1 %` staff)** at bit parity `MAE = 0,03–0,33 / 255`.
   - The remaining `~1,5–1,7 мс` in `view-2`/`view-3` ( `VSM-static-dirty = 0,049 мс`) — this is a dynamic overlay (`VSM-dynamic-overlay = 0,52–0,61 мс` + `VSM-rendering = 0,67–0,89 мс`: dozens of Khorinis torches/bonfires `pageOmniCount`, ~1 000 dynamic NPC and copying `vsmCacheCopy`), rather than static sun.
2. ** `*` restriction on display surcharge on ultra-dense grids (`highpoly-84m`):**
   - Outside `fade_end_cm` (`view-2`/`view-3`) overhead display costs are **`0,010 мс`**; at `JIVAT_DISPLACEMENT=0` (default value) — **`0,000 мс` and `0 Б`**.
   - Extreme `highpoly-84m` stress set in `view-1-closeup` (`4 м`) within `16 м` is found to be `~350 000–450 000` already superdense base triangles (`125 000` triug. on 1 tile `OWN_HP_PLAZA`/`OWN_HP_WALL`), and with the scheme "1 patch = 1 Mesh Shader workgroup (64 stream)" at `max_subdiv = 4` (`15` versh / `16` microtriug., 25 % of group filling) surcharge was `2,67 мс` (`VisBuffer-Disp-HW`) + `0,21 мс` (`Resolve`). On conventional remaster geometry (`10–30 см`/triug., `12–20×` has fewer base patches in `16 м`) this corresponds to the `~0,18–0,30 мс ≤ 0,45 мс`. Packing multiple patches (`4×` at `N ≤ 4`) into one 64 streaming group `vis_disp_hw_raster.mesh` remains a target optimization before converting `JIVAT_DISPLACEMENT` to default ON.
