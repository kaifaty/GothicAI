#  Nanite Voxels Research and Architecture for Trees (`.clod` v5)

Date: 2026-12-09 · User solution: **Option A — Nanite Voxels** · Related documents: [phase plan 7](../../../docs/render-opt-phase7-plan.md), [tree-cluster](../../../docs/trees-nanite-plan.md), [ 2 step of opaque spruce](../2026-11-16-modern-trees/tree-nanite-step2.md), [phase report 7.1](../2026-12-08-nanite-phase7/README.md).

## 1. Purpose and objective setting

Current trees in `perf-trees.bench` (`1 024` ate `2560×1440` RTX 3080, Vulkan `RT+GI+VSM`, the baseline after the 7.1 — `9b0ed5669`) stage suffers from two system problems at the same time:

1. **The price of the render (`12,4–17,1 мс` GPU P50):**
   - `VisBuffer-HW-AlphaTest` takes **`2,49–4,98 мс`** (`20–29 %` of the entire frame) due to **`41,6 %` clear-text** on needle cards, 15–30 layers overlap and disengaged hardware Early-Z. Experiment 7.1a proved that sorting Front-to-Back the back-up effect on the cards (`+3,5…+4,1 %`).
   - `GI-Trace` (`0,92 мс`) + `GI-Lighting` (`1,24–1,37 мс`)  **`~2,29 мс`** is spent on `45 167` traceability of card triangles with `any-hit` alpha test.
   - `VSM-rendering` spends **`1,12–1,37 мс`** on multiple submissions and alpha tests of cards to shadow pages.
2. **Visual ceiling and dead end of pure triangular LOD:**
   - Flat `AlphaTest` cards give paper edges, alpha flickering and flat lighting without crown volume.
   - In the `tree-nanite-step2.md` 100 experiment, opaque 3D needles (`480 289` triug. per spruce) gave a live near volume but the classic rib simplification (edge collapse) hit the **`249 926` triangle** (`−47,96 %` on 50 px) due to disconnected shoots and shared cut boundaries.

**Purpose of the programme Nanite Voxels:** build a three-stage vegetation architecture without a single `AlphaTest` triangle:

- **Near-range plan (`0–25 м`, projection of voxel `> 1,2 px`):** 100 % opaque 3D needles/leaves in standard triangular cluster DAG (full Early-Z, micro shadows, **Crown Normal Transfer** + baked intracrown AO).
- **Average plan (`25–150 м`, projection of voxel `≤ 1,2 px`):** **Nanite Voxel Bricks (`4×4×4`, 64-batter-mask)** within the general format `.clod` v5, `ClusterPagePool`, 2-Pass Hi-Z `VisBuffer`, bone wind bone wind (`tree_pose.comp`) and `VsmCache`.
- **Long-range plan (`> 150 м`):** existing octahedral imposto D6.6 (`6,97 мс` on the `1 024` tree).

---

## 2. Industry benchmark (UE 5.6/5.7 Nanite Foliage /The Witcher 4) and the traps

Materials Epic Games / CD Projekt Red (*Unreal Fest 2025 / SIGGRAPH 2025: Nanite Foliage*, *The Witcher 4 Tech Demo*, UE 5.6–5.7):

### Reference numbers and principles

| Parameter | Industry benchmark (UE 5.6/5.7 Nanite Foliage) | Adaptation for Jivat (`.clod` v5) |
|---|---|---|
| Base cell | Brick **`4×4×4`** voxels with **`uint64` bat-mask** (`64` bit = `8 Б`) | Exactly **`4×4×4`**, `uvec2 occMask` (`64` bit = `8 Б`) |
| Granularity of the cluster | The cluster combines many `4×4×4` bricks (a single BVH/page unit) | **Up to `64` bricks per cluster** (`≤ 4 096` voxels/clusters –) fits perfectly into our 6-bit `primId (0..63)`  `VisBuffer` |
| The threshold of the transition Triangles → Voxels | When the voxel size is projected into the **`~1–1,5 px`** screen | General metric `Group::errorCm` / `pagedProjectError <= lodPx` (`voxelSize ≈ 4 см` = `~22–26 м` transition `1440p`) |
| Preservation of silhouette | Offline coating aggregation (Shape Preservation / Coverage) without thinning and bloating | 3-axial projection assessment of the coating + Beer-Lambert of the `V0→V1→V2→V3` convolution + control of the crown lumen (`≤ 1,0 п.п.`) |
| Rasterization |  compute-program rasterizer in `VisBuffer` with early screening in depth (Front-to-Back / Hi-Z) | Compute `vis_voxel_raster.comp` (Vulkan `64-bit atomicMax` + Metal 2-pass `32-bit`) with 2-Pass Hi-Z and 10-step-by-step 3D DDA in registers |
| Wind | Bone hierarchy (Nanite Foliage Skeleton / Assembly bones) instead of fragile WPO |  `ClusterPages::TreeBone` + `tree_pose.comp` (`1` matrix `TreePose` per brick) |

### Six known UE 5.6/5.7 traps and protection from day one

1. **Mixing bark and foliage in one voxel cluster** → "soapy" patches of green on the trunk and brown on the needles.
   - *Protection:* strong `material` (`Triangle::locked` /flag `materialIsFoliage`). The stem and skeletal branches (`6 422` triug. in spruce) remain common opaque triangular clusters at all distances to the impostor; oxelize **foliage/needle-only**.
2. **"Cubic" lighting and brightness/glare jump at the junction `3D-иглы ↔ Воксели`.**
   - *Protection:* **never use the cube face** in quality lighting-standard. Each occupied voxel stores **square-weighted** (already with **Crown Normal Transfer**), **linear** (tone shift tolerance `≤ 0,5 %`), **Crown Openness (`AO`)** in the [`crown_light.glsl`](../../../Jivat/shader/lighting/crown_light.glsl) (`CrownShadeFloor = 0,25`) convention and **normalization (Toksvig)** added to the `roughness` bricks to prevent far voxels from flickering speculatively.
3. **"Baldness" (holes) or "blowning" (cotton comas) when voxelizing thin needles.**
   - *Protection:* instead of spot sampling (loss 80 % of needles) or blind dilatation (inflates to 16–32 cm), we consider **continuous 3 axial coating `cov ∈ [0, 1]`** for each voxel. When convolution `2×2×2 → 1` combine coating according to the optical law pass-through $c_{\text{parent}} = 1 - \prod (1 - c_{\text{child}})$ along-axis and binarize `4×4×4` brick with preservation total projection coating (light in the tolerance `≤ 1,0 п.п.`, the technique from [`tree-nanite-step2.md`](../2026-11-16-modern-trees/tree-nanite-step2.md)).
4. **The gap between the crown wind and the branches / false screening at the borders.**
   - *Protection:* Jivat already has bone wind (`274` bones in spruce, `tree_pose.comp`) and offline-bloating spheres `offlineWindBounds` (`computeTreeWindTravel`). Each `4×4×4` brick is attached to the dominant `boneId` (`12 бит`) bone and rotated/shifted entirely by a single matrix `TreePose` – zero gap with branches, accurate `motionVectors` via `meta.y` (past frame) and strict conservatism of Hi-Z boundaries and VSM.
5. **Degradation of VSM shadows on voxel foliage** (keynote UE 5.7).
   - *Protection:*  Jivat `vsm.pageData` – hardware Z buffer (`D16/D32F`, [`renderer_vsm.cpp:131`](../../../Jivat/common/graphics/renderer_vsm.cpp#L131)). Voxel clusters in `-DVSM` are sent to the dedicated `vsmVoxelClusters[]` queue (on the finished `vsmDispClusters[]` template) with **`2×` the more severe `lodPx` threshold on the `mip >= 2`** and are drawn by the hardware piplin `vsm_voxel_raster.{mesh,vert,frag}`: for `≤ 2×2` bricks of VSM texel, a dense depth without DDA (`0` texture samples is output pure Early-Z), and 10-step DDA is only enabled on large nearby bricks `mip 0`.  `VsmCache` (`mip >= 2` static is fully maintained).
6. **Bad or expensive RT shadows / GI rays on voxels and cards.**
   - *Protection:* [`ClusterPagePool::decodeRootProxyGraph`](../../../Jivat/common/graphics/clusterpagepool.cpp#L117) building RT Proxy-BLAS from root pages `.clod`. For voxel root clusters, it deterministically generates **100 % opaque greedy-meshed shell (`~400–600` triug. per crown + trunk)** without a single `any-hit` alpha test. This automatically closes the target **7.2b** (`GI-Trace` + `GI-Lighting`).

---

## 3. Audit of opportunities and gaps Jivat

Analysis of the codebase (`origin/main`, `d52c5d211`) showed that that the Nanite core in Jivat **structurally** to Nanite Voxels is without altering the visibility buffers BVH and page streaming:

### What is already available and reused without changing contracts

| Subsystem | Files | Ready for Nanite Voxels |
|---|---|---|
| **Free flag of the cluster** | [`clusterpages.h:22-24`](../../../Jivat/common/graphics/mesh/clusterpages.h#L22-L24), [`cluster_page_decode.glsl:16-18`](../../../Jivat/shader/materials/cluster_page_decode.glsl#L16-L18) |  4-bit `clusterFlags` (`colorBitsAndStride[31:28]`) has bits occupied `1`, `2`, `4`. ** `3` (`ClusterFlagVoxel = 8u`) bit free!** |
| **64- Vulkan bit and 32 bit Metal `VisBuffer`** | [`vis_sw_raster.comp`](../../../Jivat/shader/materials/vis_sw_raster.comp), [`vis_resolve.frag:350-440`](../../../Jivat/shader/materials/vis_resolve.frag#L350-L440) | `visId = ((visClusterIdx + 1) << 7) \| (bit6 << 6) \| (primId & 0x3F)`. 6- `primId (0..63)` addresses **`brickIdx (0..63)`** directly in **`+0 Б` pixel-wise** and **0 format-shift** `visBuf64` / `visDepth32` / `visSwId32` / `visIdTex`! |
| **64 KiB  4-Ar BVH pages and LRU** | [`clusterpages.h`](../../../Jivat/common/graphics/mesh/clusterpages.h), [`cluster_bvh_eval.comp`](../../../Jivat/shader/materials/cluster_bvh_eval.comp), [`cluster_page_cull.comp`](../../../Jivat/shader/materials/cluster_page_cull.comp) | `InPageCluster` fixed to 64 B (1 cache line). `ClusterBVH`, prefixed LRU, 2-Pass Hi-Z (`vis_hiz_retest.comp`) and `selectCutBvh` work strictly `bounds` and `InPageGroup::errorCm` are independent of the type of primitive within the cluster. |
| **Bone wind and `motionVectors`** | [`tree_pose.comp`](../../../Jivat/shader/materials/tree_pose.comp), [`vis_tree_deform.glsl`](../../../Jivat/shader/materials/vis_tree_deform.glsl) | `treePoseMeta[rigIdx]` stores pointers to the `TreePose` palettes of current (`meta.x`) and past (`meta.y`) frames. |
| ** `VIS_RESOLVE_FOLIAGE` basket and crown light** | [`vis_tile_classify.comp:134-138`](../../../Jivat/shader/materials/vis_tile_classify.comp#L134-L138), [`vis_resolve.frag:878-897`](../../../Jivat/shader/materials/vis_resolve.frag#L878-L897), [`crown_light.glsl`](../../../Jivat/shader/lighting/crown_light.glsl) | Bin 3 already routing all objects with `rigPoseRef != 0` / `BK_FOLIAGE` / `BK_CROWN` and displays `GBufFoliageBit`, `GBufCrownBit`, `outOrm.{b,a}`. |
| ** VSM-Special Geometry queue** | [`clusterpagepool.cpp:856-872`](../../../Jivat/common/graphics/clusterpagepool.cpp#L856-L872), [`renderer_vsm.cpp:480-520`](../../../Jivat/common/graphics/renderer_vsm.cpp#L480-L520), [`vsm_disp_raster.vert`](../../../Jivat/shader/virtual_shadow/vsm_disp_raster.vert) | Ready-made `vsmDispClusters[]` + `vsmDispInd[]` + `vsm_page_prepare.comp` + Z graphics pass for Vulkan and Metal (`MS=1/0`). |
| **Generator of opaque spruce and bone rig** | [`scripts/content/mesh3d/blender/fir_nanite.py`](../../../scripts/content/mesh3d/blender/fir_nanite.py), [`scripts/convert/convert.cpp:1414`](../../../scripts/convert/convert.cpp#L1414) | He can collect 480k squirrel 274- with bone rig and pack it through `content-convert cook-tree-clod`. |

### Specific gaps what (needs to be implemented)

1. **Offline builder of voxel levels DAG (`ClusterLod` + `ClusterPages` + `MeshClusterLod` v5):**
   - `ClusterLod::buildFoliage` stops simplification on the `~250k` triug. The second phase is needed: the continuation of DAG from the terminal triangular groups of foliage to the 4-level pyramid of voxel clusters (`V0 → V1 → V2 → V3`),  `ClusterFlagVoxel` packaging in 64 KiB pages and `.clod` **v5** (serialization backward read compatibility `v2/v3/v4`).
2. **Routing `ClusterFlagVoxel` to `VisBuffer` and `VSM`:**
   - In `cluster_bvh_eval.comp`, `cluster_page_cull.comp` and `vis_hiz_retest.comp` add `(cFlags & CLUSTER_FLAG_VOXEL) != 0u` verification and dedicated  `VisBuffer-Voxel` queue cut ( `visIndexLists[]` + `visDrawIndirect[]`) and `-DVSM` queue cut `vsmVoxelClusters[]` / `vsmVoxelInd[]`.
3. **Compute-rasterizer `vis_voxel_raster.comp` (Vulkan 64-bit + Metal 2-pass 32-bit):**
   - New shader with `VISBUF_64`, `VISBUF_32_DEPTH`, `VISBUF_32_ID` (full parity with the `vis_sw_raster.comp`).
4. **Voxel branch in `vis_resolve.frag` (inside `VIS_RESOLVE_FOLIAGE` / `VIS_RESOLVE_HEAVY` / fallback):**
   - Early `if ((cFlags & CLUSTER_FLAG_VOXEL) != 0u)` to `pagedProcessPrimitive`: Recovery of `(x, y, z)` within `brickIdx` by camera beam + depth decoding per-voxel attributes via `bitCount`, `outDiffuse`, `outNormal`, `outOrm` (with Toksvig-roughness, `crownShade`, `foliageTranslucency`) and `outMotion` (via `meta.y`).
5. **VSM- `vsm_voxel_raster.{mesh,vert,frag}` and greedy-meshed RT Proxy-BLAS rasterizer `decodeRootProxyGraph`.**
6. **Visual upgrade of the original 3D-el (V4):** adding **Crown Normal Transfer**, baked deep `COLOR_0.a` (crown openness), needle color variation and dry lower branches to the spruce generator so that both the near- 3D plan and the voxel middle plan look at the modern AAA level.

---

## 4. Technical specification of `.clod` v5 and GPU pipeline

### 4.1.  `.clod` v5 version and header `InPageCluster` (64 byte)

-  [`Jivat/common/meshclusterlod.h`](../../../Jivat/common/meshclusterlod.h) adds `constexpr uint32_t VoxelVersion = 5u;` (reading `v2/v3/v4` is unchanged; assets without voxel clusters can remain `v4`, with voxels written as `v5`).
- V `ClusterPages`:
  - `constexpr uint32_t PageFlagVoxels    = 8u;` (in `PageHeader::flags` / `InPageHeader::flags`).
  - `constexpr uint32_t ClusterFlagVoxel  = 8u;` (bit 3  `InPageCluster::colorBitsAndStride[31:28]`).
- **`InPageCluster` maintains exactly 64 byte (`static_assert(sizeof(InPageCluster) == 64)`).** When `(clusterFlags() & ClusterFlagVoxel) != 0u`, fields are interpreted as:

| Words (`clWord + N`) | Field `InPageCluster` | Meaning for the voxel cluster (`ClusterFlagVoxel = 8u`) |
|---|---|---|
| `0..3` | `bounds` (`vec4`) | Conservative sphere of visibility in local coordinates (already taking into account the `offlineWindBounds`!) |
| `4..6` | `qOrigin[3]` (`ivec3`) | The beginning of the local grid of the cluster in `positionStep` quanta (see paragraph) |
| `7` | `materialAndCounts` | `material:16` \| `brickCount:8` (`1..64`) \| `voxelFormat:8` (`0` = `4×4×4` compact 16b/vox) |
| `8` | `groupRefs` | `localRefinedGroup:16` \| `localParentGroup:16` (triangularly!) |
| `9` | `bitCounts` | `gridOriginBitsX:5` \| `Y:5` \| `Z:5` \| `reserved:10` \| `level:7` ( `level` bit position is unchanged!) |
| `10` | `colorBitsAndStride` | `reserved:16` \| `brickHeaderWords:8` (`6`  = 24 B) \| `reserved:4` \| `flags:4` (`bit 3 = 1`, `bit 2 = TreeSkin`) |
| `11` | `baseColor` | Average color of the `RGBA8` (cluster diagnostics / fallback) |
| `12..13` | `qUvOrigin[2]` | `voxelPayloadWords:32` (volx-size) \| `totalOccupiedVoxels:32` |
| `14` | `uvStep` (`float`) | **`voxelSizeCm`** — rib size of one voxel in centimeters (e.g `4.0`, `8.0`, `16.0`, `32.0`) |
| `15` | `dataOffsets` | `brickTableWordOffset:16` (beginning of the brick header array) \| `voxelAttrWordOffset:16` (beginning of the compressed array of attributes of occupied voxels) |

> **Invariant:** `bounds` (`0..3`), `material` (`7[15:0]`), `groupRefs` (`8`), `level` (`9[31:25]`)  `cFlags` (`10[31:28]`) is found on **same-shift**, similar to triangular clusters! `cluster_bvh_traverse`, `cluster_bvh_eval`, `cluster_page_cull`, `vis_hiz_retest` and `selectCutBvh` reads metadata **branchless**.

### 4.2. Compact layout of `4×4×4` brick (24 B + 2 B / occupied voxel)

Each voxel cluster contains `brickCount ∈ [1..64]` bricks.

**Heading of one brick (`6 × uint32 = 24 байта`, `brickTableWordOffset + brickIdx * 6u`, alignment of 8 B):**

| Word | Bits and contents |
|---|---|
| `w0` | `occMask.x` — junior 32 mask-beat `4×4×4` (`voxelIdx = x \| (y << 2) \| (z << 4)`, `z ∈ {0, 1}`) |
| `w1` | `occMask.y` — high- 32 bit mask `4×4×4` (`z ∈ {2, 3}`) |
| `w2` | `bx:6` \| `by:6` \| `bz:6` (coordinates of the brick angle in steps `voxelSizeCm` from `qOrigin`, range `0..63` voxels = `2,56 м` at `4 см`) \| `boneId:12` (`0..4095`, bone index `TreeBone`, `0xFFF` = without skin) \| `flags:2` |
| `w3` | `baseAlbedoR:8` \| `baseAlbedoG:8` \| `baseAlbedoB:8` (middle-brick) \| `baseOpenness:8` (`UNORM8` Crown Openness / AO) |
| `w4` | `baseNormalOct8x2:16` (average normal bricks) \| `roughnessToksvig:8` (`UNORM8`, base roughness + normal variance) \| `albedoSpread:8` (scale delta brightness inside brick) |
| `w5` | `voxelAttrStart:16` (index of the first occupied voxel of this brick in the array of 16-bit attributes of the cluster to `4 096` < `65 535`) \| `meanCoverage:8` (`UNORM8`, for RT proxy /debugging) \| `reserved:8` |

**Attribute of each occupied voxel (`16 бит = 2 байта`, stored in pairs in `uint32` at the address `voxelAttrWordOffset`):**
- `normalOct4x2:8` — local/absolute octahedral normal `4×2` bit (sufficient at a distance of `≤ 1,2 px/воксель`, where the brick is all `4×4 px`, while maintaining the contrast of the illuminated and shadow sides of the branch!).
- `lumaDelta:4` — signal brightness/hue correction relative to `baseAlbedo` (`±albedoSpread`), retains the texture of the tips and needle depth without striping.
- `openness4:4` — local `Crown Openness (AO)` (`0..15`) smoothly transitions to `baseOpenness` at distant levels.

**Addressing in shader (`2` instructions GPU, `0` empty cells in memory):**
```glsl
uint voxelRank(uvec2 mask, uint vIdx) {
  if (vIdx < 32u)
    return bitCount(mask.x & ((1u << vIdx) - 1u));
  return bitCount(mask.x) + bitCount(mask.y & ((1u << (vIdx - 32u)) - 1u));
}
```

**Memory estimation per 18-meter spruce (4 level voxel):**
- Average surface `4×4×4` crown brick occupancy: `~16` occupied voxels → `24 + 16 × 2 = 56 Б/кирпич`.
- `V0 (4 см, ~22–45 м)`: `~8 000`  `160` clusters (`~50` bricks/clusters) ≈ `448 КиБ`.
- `V1 (8 см, ~45–90 м)`: `~1 100` bricks ≈ `22` cluster ≈ `62 КиБ`.
- `V2 (16 см, ~90–130 м)`: `~150` bricks ≈ `4` cluster ≈ `9 КиБ`.
- `V3 (32 см, ~130–150 м, Root Page)`: `~25` brick = **`1` root-cluster** ≈ `1,5 КиБ`.
- **Total 4-level voxel pyramid spruce: `~520 КиБ` (~9 compressed pages 64 KiB)**!

### 4.3. Offline builder DAG and seamless transition `3D ↔ Voxels`

1. **Bark and foliage isolation:** `buildFoliage` (1 step) simplifies triangular clusters in the usual way (barrel/branch – triangular DAG to rough levels; foliage – up to the natural threshold of edge-collapse stop, when further fusion of the ribs breaks the boundaries / area).
2. ** `V0` generation from the original L0 foliage geometry** (not from a simplified one, so as not to accumulate an error!):
   - Break the crown volume into a `voxelSize0 = 4 см` lattice (configured by the `VoxelBuildOptions::baseVoxelSizeCm` parameter, by default `4 см` for conifers and `5–6 см` for broadleafs).
   - For each leaf triangle (L0), sample the surface (or conservatively rasterize in 3 orthogonal projections on the `4×4×4` subgrid inside the voxel), accumulating on the voxel:
     - `areaSum`, 3-axial projections of the coating `(covX, covY, covZ)` according to the formula Beer-Lambert,
     - weighted linear albedo (with a sample of the texture of the material in UV, including UV tyling and vertex color),
     - the weighted normal (including Crown Normal Transfer) and the total length of the `|Σ area·N|` normal for **Toksvig-variance** $\sigma^2 = \max(0, \frac{1 - \|\bar{N}\|}{\|\bar{N}\|})$,
     - weighted `Crown Openness` (`COLOR_0.a`),
     - histogram of `Skin` bone scales → selection of `boneId` brick by maximum total area weight.
   - Binaryization `4×4×4` brick: We sort brick voxels by brick `cov` and activate the top-$K$ voxels, right so that the projection coating of the brick coincides with the reference coating of L0 triangles (excludes both holes and inflating).
3. **Hierarchical convolution `V0 → V1 (8 см) → V2 (16 см) → V3 (32 см)`:**
   - Grouping bricks by Morton code (spacely compact blocks up to `64` bricks, trying to keep a single branch / bone in one cluster for locality of the cache `treePosesRaw[]`).
   - V `ClusterLod::Group`:
     - The terminal triangular groups of foliage no longer have `errorCm = +∞` Instead, they're moving into `parentGroup` with `errorCm = voxelSize0 * kVoxelErrorFactor` (calibration `kVoxelErrorFactor ≈ 1.0`to switch to `V0` it was very strict when `1 воксель ≈ 1,0–1,2 px`!).
     - Similar to `V0 → V1` at `errorCm = voxelSize1`, `V1 → V2` at `voxelSize2`, `V2 → V3` at `voxelSize3`,  `V3` is terminated by the terminal group `errorCm = +∞` (lies in Root Page along with the rough trunk).
   - **Monotony of DAG (`parent.errorCm > refined.errorCm`) and 100 % volume coverage:** at the junction with triangular clusters, the `G_tr_to_v0` group combines the spatially corresponding block of triangular clusters and the `V0` bricks replacing them with the general sphere of `Group::bounds` – therefore **at any point of view there are no holes or double drawings**!

### 4.4. Computational rasterizer `vis_voxel_raster.comp` (Vulkan + Metal)

- **Input:**  `VisBuffer-Voxel` queue (new cut in `visIndexLists[]`, counters and `dispatchIndirect` in `visDrawIndirect[]`, filled in from `cluster_bvh_eval.comp`, `cluster_page_cull.comp` and `vis_hiz_retest.comp`  `(cFlags & CLUSTER_FLAG_VOXEL) != 0u`).
- **Organization workgroup:** `local_size_x = 64` — **1 workgroup = 1 voxel cluster (`<= 64` bricks)**, 1 streaming processor 1 brick (`brickIdx = gl_LocalInvocationID.x`).
- **Step-by-step algorithm (for each brick):**
  1. Decode the header of the brick (`occMask`, `bx/by/bz`, `boneId`). If `occMask == uvec2(0)`, the output.
  2. Build a brick matrix in world coordinates:
     - If you have `rigPoseRef != 0 && boneId != 0xFFF`, read `TreePose` once (`visPullTreePose(meta.x + boneId)`) and get it `M_world = instMat * poseMat`.
     - Transfer `M_world` to the `[0..4]^3` brick space (single = `1.0`, shift = `brickOriginCm`, scale = `voxelSizeCm`).
  3. Project 8 angles OBB of the `[0..4]^3` brick into the screen coordinates `[minX, maxX] × [minY, maxY]` and `minZ`.
  4. **Brick-level dropouts:** frustum, `minZ > 1.0`, quick `zbufferTex` (test for small bricks).
  5. **Selection of rasterization branch by screen size of brick (`wPx × hPx`):**
     - **Fast Path A (`wPx <= 2 && hPx <= 2`, ~70 % of long-distance/medium bricks):**
       - Project the center of gravity of occupied voxels (or check the `1..4` of the covered pixel with one beam); if the beam hits the occupied voxel (or when `<= 1 px` is taken `minZ` of the nearest occupied angle), write `visId = ((visClusterIdx + 1u) << 7u) | (1u << 6u) | (brickIdx & 0x3Fu)` via `atomicMax(visBuf64)` (Vulkan) or 2-pass `visDepth32`/`visSwId32` (Metal).
     - **Fast Path B (`2 < max(wPx, hPx) <= 12 px`, middle-level):**
       - Invert the affine `3×3` brick matrix (orthonormal rotation + uniform scale `voxelSizeCm` → inversion costs `1` transposition + `1` multiplication by `invVoxelSize`!).
       - For each pixel `(px, py)` in `[minX..maxX] × [minY..maxY]`:
         - First, an early `minZ <= zbufferTex[px, py]` and `minDepthKey > (visBuf64[pixIdx] >> 32)` depth test (saves 100 % DDA for already drawn trunks/crowns!).
         - Calculate the camera beam in the local space of the `[0..4]^3` brick, cross with the slab `[0, 4]^3` (`tEnter, tExit`).
         - Run **unconditional Amanatides-Woo 3D DDA** (maximum **`10` stepping-step** on `4×4×4` lattice, check bit in registers `occMask.x / occMask.y`, **`0` commemoration**!).
         - When you first hit the set bit: calculate the exact `hitWorldPos` at the input to the voxel → `hitDepth = clipZ / clipW`, write `(depthKey << 32) | visId` through `atomicMax`.
     - **Fallback Path C (`max(wPx, hPx) > 12 px`, rare case: streaming did not have time to load a 3D page near):**
       - Add the index of a large brick in `shared uint sBigBricks[64]` and after `barrier()` process it **cooperatively all workgroup (64 pixel flow AABB)** to exclude warp-divergence on one thread!
- **Parity Apple Metal:** exactly `vis_sw_raster.comp`, the shader compiled in 3 variant `-DVISBUF_64` (Vulkan), `-DVISBUF_32_DEPTH` and `-DVISBUF_32_ID` (Metal). In `VISBUF_32_ID`, pixels that do not match `visDepth32[pixIdx]` are passed to the DDA!

### 4.5.  resolve in `vis_resolve.frag` (0 texture samples!)

 `vis_resolve.frag` (the branch is active in `VIS_RESOLVE_FOLIAGE`, `VIS_RESOLVE_HEAVY` and QQ fullscreen fallback):
1. After reading `visPayload[visClusterIdx]`, read `cFlags` from the cluster header (`clusterPageWords[clWord + 10u] >> 28u`).
2. If `(cFlags & CLUSTER_FLAG_VOXEL) != 0u`:
   - `brickIdx = primId` (`0..63`).
   - Read 6 words for the title of the brick (`occMask`, `bx/by/bz`, `boneId`, `baseAlbedo`, `baseOpenness`, `baseNormalOct`, `roughnessToksvig`, `albedoSpread`, `voxelAttrStart`).
   - Recover `worldPos` from `(gl_FragCoord.xy, gl_FragDepth)` via `scene.viewProjectInv` (or `invViewProj`), translate to the local space of the `[0..4]^3` brick and shift to `+0.015 * localRayDir` along the beam inside the voxel → `(ix, iy, iz) = clamp(ivec3(floor(pLocal)), 0, 3)`, `vIdx = ix | (iy << 2) | (iz << 4)`.
   - If the `vIdx` bit is set in `occMask`: read the 16 bit attribute by `rank = voxelRank(occMask, vIdx)` → get the exact `voxelNormal`, `voxelAlbedo`, `voxelOpenness`. If a tangential rib happened 1-ULP miss, take `baseNormal / baseAlbedo / baseOpenness` brick (0 artifacts 0 black-pixel!).
   - Transform `voxelNormal` into world coordinates `instMat * curBonePose`.
   - Recording G-Buffer:
     - `outDiffuse.rgb = voxelAlbedo` (linear /sRGB according to the convention `vis_resolve.frag`),
     - `outNormal = encodeNormal(worldNormal)`,
     - `outOrm = vec4(1.0, roughnessToksvig, translucency, gbufCrownShadeCode(crownShade(voxelOpenness)))`,
     -  `GBufFoliageBit` and `GBufCrownBit` flags in `outDiffuse.a` (identical to triangular trees!),
     - `outMotion`: calculate `prevWorldPos = prevInstMat * prevBonePose * localPos` (1 matrix `meta.y + boneId`) → the exact vectors of motion for TAA and Motion Blur!
   - **Number of texture readings in resolve for voxel pixels: `0`!**

### 4.6. Shadows VSM (`vsm_voxel_raster.{mesh,vert,frag}`) and RT Proxy-BLAS

- **VSM (`vsm.pageData` — hardware Z buffer):**
  - V `cluster_bvh_eval.comp` / `cluster_page_cull.comp` (`-DVSM`):
    - For `ClusterFlagVoxel` clusters on `sunMip >= 2`, use the double `lodPx * 2.0` threshold so that the VSM far pages receive only `1–5` rough voxel clusters per tree.
    - Surviving `(instanceId, pagedMeshletId, bucketId, vsmEntry)` pairs are written in `vsmVoxelClusters[]` / `vsmVoxelInd[]` (and counted in `vsm_page_prepare.comp` to ensure that dirty dynamic pages are cleaned/restored just as they are for the first time `vsmDispClusters`).
  -  `vsm_voxel_raster.{mesh,vert}` + `vsm_voxel_raster.frag` graphics pass is executed inside existing render pass `pageData` (for `MS=1` — mesh shader, 1 WG = 1 cluster 1 Billboard Quad / 2 Triug. on a brick;  `MS=0` — vertex shader, `brickCount * 6` vertices, identical `vsm_disp_raster`):
    - If the size of the brick projection in VSM-texels `<= 2×2` → fragmentary shader does not start DDA and writes the depth of the front surface of the brick (`0` branches, hardware Z test).
    - If `> 2×2` Texels (Near `mip 0` Pages) → 10 Step Orthographic 3D DDA by `uvec2 occMask` in registers, `discard` by miss, `gl_FragDepth = hitDepth` by hit.
- **RT Proxy-BLAS (`decodeRootProxyGraph`):**
  - When decoding the root pages in [`clusterpagepool.cpp:117`](../../../Jivat/common/graphics/clusterpagepool.cpp#L117):
    - Ordinary triangular clusters (trunk and main branches) are decoded as before.
    - For root voxel clusters (`V3`, `voxelSize = 32 см`, `~25` bricks per spruce) a deterministic **greedy meshing** of the outer faces is performed (`32 см` or `2×2×2` enlarged `64 см`) → `~400–600` **100 % opaque** triangles with averaged crown color/normality.
    - The proxy crown material is labeled **opaque** in RT scene (`0` `any-hit` shaders in `GI-Trace`, `GI-Lighting` and QQ `Reflections`!).

### 4.7. Sliding flag and compatibility

-  **`JIVAT_NANITE_VOXELS=0|1`** / `[INTERNAL] naniteVoxels=1` (`env > ini`, default `1` after acceptance V4).
- With `naniteVoxels=0`, the cookie and the runtime work on a pure triangular `.clod` v4 /staff content path without changing existing scenes and assets.

---

## 5. Estimated productivity budget (`1 024` Ere, RTX 3080, `2560×1440`)

| Passage GPU (`perf-trees.bench`, `view-1/2/5`) | Current base (`45k AlphaTest`, `9b0ed5669`) | Forecast **Nanite Voxels** (`3D + Voxels + D6.6`) | On what |
|---|---:|---:|---|
| `VisBuffer-HW-AlphaTest` | **2,49–4,98 ms** | **0,00 ms** | Completely eliminating `AlphaTest` in trees |
| `VisBuffer-HW` + `SW` (3D needle `< 25 м` + barrels) | 0,40–0,60 ms | ~1,0–1,4 ms | Near 15–20 trees in 3D (100 % Early-Z + Hi-Z) |
| **`VisBuffer-Voxel`** (bricks `25–150 м`) | — | **~0,4–0,7 ms** | ~12–15k voxel clusters, 10-step DDA in registers, 0 textures |
| `VisBuffer-Resolve` | 1,07–1,08 ms | **~0,7–0,8 ms** | 0 texture Samples for Voxel Pixels |
| `VSM-rendering` | 1,12–1,37 ms | **~0,5–0,8 ms** | 0 `AlphaTest`, `2×` brute VSM LOD on `mip ≥ 2`, `VsmCache` |
| `GI-Trace` + `GI-Lighting` | 2,16–2,29 ms | **~1,2–1,5 ms** | Opaque greedy-meshed RT Proxy-BLAS (`~500` triugue., 0 `any-hit`) |
| Other passages (`DirectSun`, `Grass`, `Post`, `Ambient`...) | ~5,0–6,5 ms | ~5,0–6,0 ms | They are unchanging (part of the time has already been accelerated 7.1) |
| **Total GPU P50 (`2560×1440` native)** | **12,4–17,1 ms** | **~8,5–10,5 ms** *(~7,5–9,0 ms with 7.3a Async)* | **`−4,5…−7,0 мс`** and a qualitative leap of image! |
| **Totally GPU P50 (`TAAU 0.5 → 1440p`)** | ~6,0–7,0 ms | **~4,5–5,5 ms** (`> 180 FPS`) |  120 FPS stockpile even in the densest forest |
| **VRAM** | `5 584 МиБ` | **≤ `5 584 МиБ`** (`~+0,5 МиБ`/rock pool) | Less BLAS memory in RT scene overrides `+0,5 МиБ` pages |

---

## 6. Acceptance criteria and phased plan (V1–V5)

### Acceptance criteria (Acceptance Gates)

1. **Format correctness and determinism (V1):**
   - Bitwise determinism `.clod` v5 (`ClusterPages::digest64` identical ARM64 and x86-64).
   - 0 holes 0 double-drawing `selectCutBvh` (triangles ↔ `V0 ↔ V1 ↔ V2 ↔ V3`), 100 compliance `parent.errorCm > refined.errorCm`.
   - Offline deviation of the `V0..V3` crown lumen from the reference 3D spruce: **`≤ 1,0 п.п.`**, linear albedo shift: **`≤ 0,5 %`**.
2. ** Vulkan parity and Apple Silicon Metal (V2–V3):**
   - Synthetic GPU Contract (`gothic-mesh-impostor-test --gpu` / New Voxel Test) `vis_voxel_raster` (Vulkan 64-bit vs Metal 32-bit 2-pass) and `vis_resolve` (voxel vs reference CPU raycast) — **`MAE ≤ 0,5/255`**, `0` Lost Pixels at the Brick Seats, `JIVAT_MS=1` and `=0` PASS.
   - `scripts/engine_layers.py check --base origin/main --strict` = `0` breach; `scripts/debt.py check` = PASS; `TAA=0` parity on existing non-Voxel scenes (`highpoly-nanite`) **`MAE = 0`**.
3. **Wind, VSM and RT-GI (V3):**
   - At maximum wind (`84,75 см` deviations in spruce) 0 gaps between the trunk and voxel crown 0 clipping Hi-Z/VSM borders, exact `motionVectors` (`0` doubles TAA).
   - No light/shadow dips in `VSM` and `RT-GI` under the crown; `GI-Trace + GI-Lighting` below the card base at least **`−0,5 мс`**.
4. **Pilot 1 024 fir and user acceptance (V4):**
   - `perf-trees.bench` (`2560×1440` RTX 3080, native:) **`VisBuffer-HW-AlphaTest = 0,00 мс`**, total GPU P50 on `view-1/2/5` below card base (`17,1 мс`) minimum on **`−4,5 мс`** ( `≤ 10,5 мс` target native / `≤ 5,5 мс` at TAAU `0.5`).
   - Visual reception by the user on a series of frames and a short clip of the flyby / departure:
     - near-range (`3–15 м`, 3D needles + Crown Normal Transfer + AO),
     - transition zone (`20–35 м`, `3D ↔ V0` joint without color/light/normal jump),
     - middle plan (`50–120 м`, volumetric voxel crown in wind and shadows VSM),
     - junction (`140–170 м`, `V3 ↔ D6.6`).

### Phased plan and run budget

| Stage | Contents | Audits and budget `ryzen-win` / `gq` |
|---|---|---|
| **V0. Research and specification** *(current PR)* |  UE 5.6/5.7, Jivat audit, `.clod` v5,  GPU algorithms and acceptance criteria | **0 run / 0 min** (paperwork) |
| **V1. Offline vocciliator and `.clod` v5** | `ClusterLod::buildFoliageVoxels`, `ClusterFlagVoxel`  `ClusterPages`, `.clod` v5 in `MeshClusterLod`, `decodeRootProxyGraph` (greedy-meshed RT proxy), `content-convert cook-tree-clod --voxels`, CPU coating/tone/determinism tests | **0 run Ryzen / 0 min** (build and unit tests Mac + CI) |
| **V2. `VisBuffer` Voxel Rasterizer + Resolve** | Routing `VisBuffer-Voxel` (`cluster_bvh_eval`, `cluster_page_cull`, `vis_hiz_retest`), `vis_voxel_raster.comp` (`VISBUF_64` + Metal `32_DEPTH/32_ID`), oxel-line `vis_resolve.frag`, `JIVAT_NANITE_VOXELS=0\|1`synthetic GPU-test Metal and Vulkan | **1 run Ryzen / ≤ 3 min** (validation Vulkan 64-bit on RTX 3080; Metal test Mac) |
| **V3. Bone wind, `VSM` and RT Proxy-BLAS** | `TreePose` + `motionVectors`  `vis_voxel_raster`/`vis_resolve`, `vsmVoxelClusters[]` + `vsm_voxel_raster.{mesh,vert,frag}` + `vsm_page_prepare.comp`, opaque RT Proxy-BLAS, `VsmCache` verification and `GI-Trace` | **2 run Ryzen / ≤ 6 min** (shadow-checking/wind /GI  RTX 3080; parity Metal on Mac) |
| **V4. Pilot AAA-ere and bench `perf-trees` (1 024 spruce)** | Upgrade of the spruce generator (3D-needles + Crown Normal Transfer + baked deep AO + per-instance)tone, `fir-a.clod` v5, A/B `perf-trees.bench` (`45k AlphaTest` vs `3D+Voxels+D6.6`), near/medium/long-range frames and transition clip for user acceptance | **4 run Ryzen / ≤ 12 min** (2× A/B timed + 1× `TAA=0` parity + 1 x clip / frames) |
| **V5. Replication to 7 of the remaining breeds** *(after-admission V4)* | Tall spruce, groups of fir trees, oak (wide-leaved calibration `voxelSize`), small deciduous, semi-naked, dead, seedling | Separate budget after the acceptance of the pilot spruce |
