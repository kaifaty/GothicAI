# Nanite-geometry – 4 phase: Deformable geometry and the unification of `tree_nanite` with a common `VisBuffer`

Date: 2026-12-07. Branch: `feat/nanite-phase4-tree-visbuffer`. Base: `origin/main` (`265ab3e5d`, completed Phase 0–3).
Plan: [docs/nanite-geometry-plan.md](../../../docs/nanite-geometry-plan.md#4-phase--deformable-geometry-and-integration-with-tree_nanite) · [docs/trees-nanite-plan.md](../../../docs/trees-nanite-plan.md).

## 1. Purpose and reference numbers

**Purpose of step 4.1:** transfer wind and geometric tree foliage (`TNDG` / `tree_nanite_pose.comp` + `BK_FOLIAGE` / `BK_CROWN`) on a single `ClusterPagePool` + 4-ar GPU `ClusterBVH` + hybrid SW/HW `VisBuffer` (c 2-Pass Hi-Z) + `vis_resolve.frag` + `VsmCache`, removing the historic dense forest blocker from 1 024 firs (`11,90 мс → ≤ 8,0 мс` P50 on RTX 3080 in `2560×1440` Vulkan).

### Reference figures and external reference points

| Source | Configuration | Key figures |
|---|---|---|
| Archive of dense forest (`tree-8ms.md`, batch 1) | 1 024 oil (A cards `AlphaTest`), RTX 3080, 1440p TAAU | **11,90 ms** inside (`view-1`), **10,36 ms** passageway (`view-5`), **13,72 ms** low-sun; `VSM` 2,94–2,99 ms, `GBuffer` 2,78–2,91 ms, `Bough-cut+HiZ` 1,0–1,1 ms; **82,77 %** the triangular needles (3,671 million out of 4,435 million) are completely closed and give 0 pixels |
| `tree-nanite-step2.md` (Stage 2) | Opaque geometric spruce A (`fir-a.firg` + 274 bones) | L0 `480 289` triug. ( `6 422` bark, `473 867` needles), `249 926`, 274 bone (`Root` + 4 trunk + 34 strand + 235 shoots), max wind travel `84,75 см`; lumen ≤ 0,526 p.p., tone ≤ 0,125 % |
| UE5 Nanite Foliage (Epic) | GPU pose palette + squirrel VisBuffer | ~0,1 ms. per 100 thousand bones per GPU; opaque microfaces remove overdraw material, alpha test and allow you to cut off hidden crowns by Hi-Z |
| Our Phases 2–3 (`ryzen-win`, RTX 3080, 1440p) | `ClusterBVH + VisBuffer (SW≤32 px + HW Mesh + 2-Pass Hi-Z) + VsmCache` | `VisBuffer (SW+HW+Resolve)` = `0,78–1,09 мс` on 84M+ trio.; `VsmCache` speed up VSM in `2,3–2,65×` (`VSM-static-dirty = 0,05 мс`) |

## 2. Engine audit and identified gaps

1. **Excluding trees from `.clod` and `ClusterPagePool`:**
   - `Jivat/common/resources.cpp:844`  `.clod` bans `foliage.on` (`rigid &= !found->second.foliage.on`) interference, and `anyLocked` bans `ClusterPagePool` for bifacial materials.
   - `scripts/convert/clusterlodcensus.cpp:826` o omits `Deforming` meshes in `cook-mesh-lod` and has no baking trees with `ClusterLod::buildFoliage` and bone rig.
2. **Removing trees from `VisBuffer`:**
   - `Jivat/common/graphics/visualobjects.cpp:213, 617, 1138` it duplicates `visEligible` testing three times, prohibiting `mat.foliage.on` and `mat.twoSided != Off`.
3. **No skid/riga and wind boundaries in `ClusterPages`:**
   - `InPageCluster` (64) B has free bits in `clusterFlags` (`bits 28..31` of `colorBitsAndStride`): only 0 (`GreyRgb`) bits are occupied and 1 (`SmoothNormal`).  2 (`ClusterFlagTreeSkin = 4u`) bit allows you to store `first:12 | second:12 | weight:8` (32 bit up to 4 096 bones) with **0-bat-head** for conventional static clusters.
   -  `ClusterPages::BuildOptions` does not have `vertexSkin` and `vertexWindPadCm`/`materialWindPadCm` for conservative expansion clusters and 4-ar BVH under the wind.
4. **No GPU-calculation of tree positions in `ClusterPagePool`:**
   - `tree_nanite_pose.comp` it exists only in an isolated `Jivat/tools/treenanitepilot.cpp` pilot and is not associated with a game pilot `SceneDesc` (`foliageWind`, `foliagePhase`, `foliageSwing`, `foliageFront`, `foliageFade`).
5. **Gaps in `VisBuffer` and `vis_resolve.frag`:**
   - No deformation of the vertices (no bone skin `TreePose`, no analytical `foliageMove` for `BK_FOLIAGE`) in `vis_sw_raster.comp`, `vis_hw_raster.{vert,mesh}`, `vis_resolve.frag` and VSM (`main.vert`).
   - No `BK_TWO_SIDED` support in SW (`areaSub > 0` discarded) and HW (`CullMode::Front`).
   -  `vis_resolve.frag` does not process `BK_FOLIAGE` (translucency + `GBufFoliageBit`), `BK_CROWN` (`COLOR_0.a` → `crownOpenness` → `gbufCrownShadeCode` + `GBufCrownBit` + `VF_CROWN_MASK`) and wind motion vectors for TAAU.
6. **VSM-tree-cache `ClusterPagePool`:**
   - `cluster_bvh_traverse.comp:171`, `cluster_bvh_eval.comp:237` and `cluster_page_cull.comp:266` mark `BK_FOLIAGE` dynamically **everyone** mipa `0..15`, while the staff `vsm_visibility_pass.comp:255` caches the wind trees into `staticPageData` on `mip ≥ 2` (subtext) and repainted in `DynamicOverlay` near-by `mip ≤ 1` (~16 m around the camera).

## 3. Implementation architecture (Step 4.1)

1. **`ClusterPages` + `.clod` v4 (`common/graphics/mesh/clusterpages.{h,cpp}`, `common/meshclusterlod.{h,cpp}`):**
   - `ClusterFlagTreeSkin = 4u`: compact 32-bit skin to the top (`b0:12 | b1:12 | w:8`, up to 4 096 bones) only in skin clusters; 0 overhead byte and 100 % backward compatibility for `.clod` v2/v3 and `.wcb` v7.
   - `ClusterPages::TreeBone` (32 B, `pivot[3], parent, axis[3], kind`) and `ClusterPages::BuildOptions::{vertexSkin, vertexWindPadCm, materialWindPadCm}` are conservative extensions of `InPageCluster::bounds`, `BvhChild::bounds` and `PageHeader::bounds` (with the original `lodBounds` for slice selection).
   - `.clod` v4 (`SkinnedVersion = 4`) headline-block v3 field `boneCount`, `rigHeightCm`, `rigMaxWindTravelCm` section `TreeBone[]` beforehand `pageBlob`.
   - `content-convert cook-tree-clod <glb|firg> <materials.json> <target.glb> [rig.json]` for baking trees (like geometric `.firg` with 274-bone rigs and `.glb` with `BK_FOLIAGE`) in compressed 64 KB pages + 4-ar BVH near `<target.glb>`.
2. **GPU-wind-post `tree_pose.comp` in `ClusterPagePool`:**
   - One compute-passage `tree_pose.comp` (1 workgroup = 64 stream per instance of tree with rig; 3- `Root → Trunk → Whorl → Shoot` step hierarchy in shared memory `sPose[384]` with a common fallback for arbitrary depth).
   - Considers `current` and `previous` palettes by `SceneDesc` (`foliageWind`/`Prev`, `foliagePhase`/`Prev`, `foliageSwing`/`Prev`, `foliageFront`, `foliageFade`) and instance position (running gust front + hash of place).
   - Automatic pass of distant dead trees (`fade.x == 0` → `curBase = INVALID_POSE, prevBase = INVALID_POSE`, 0 readings of the palette in the /resolve/VSM) raster and safe rollback to the resting position when reaching the ceiling of the buffer (poses without memory overflow).
   -  1 runs once per frame in `ClusterPagePool::updateTreePoses(...)` to `VisBuffer` and `VSM`.
3. **Unified deformation and bilateral `VisBuffer` (`vis_tree_deform.glsl`, `vis_sw_raster.comp`, `vis_hw_raster.{vert,mesh}`, `vis_resolve.frag`, `main.vert`):**
   - Total GLSL Module `vis_tree_deform.glsl`: If the cluster has `CLUSTER_FLAG_TREE_SKIN` and a valid posture slot → bone skinning from `treePosesRaw[]`; if the `BK_FOLIAGE` is a regular `foliageMove(...)`. It is used in SW raster, HW raster Resolve (current + previous for TAAU motion vectors) and VSM (`main.vert`,  `L_TreePoseInstMap = 10`, `L_TreePoseMeta = 11`, `L_TreePoses = 27` slots for `T_OBJ`, strictly non-intersecting with `Morph`/`Landscape` and `< 31`  Apple Metal).
   -  `vis_sw_raster.comp`: `(bFlags & BK_TWO_SIDED) != 0u && areaSub > 0` exchanges `q1 ↔ q2`, `z1 ↔ z2` and sets the `frontFacing = 64u` (bit precisely maintained top-left fill rule).
   - V `vis_hw_raster`: separate indirect queue `hw2Sided` for `BK_TWO_SIDED` (`CullMode::NoCull`, `visDrawIndirect[24..31]`, `visIndexLists[visCap*3..]`) and **2D Mesh Shader dispatch (`X ≤ 32 768`, `Y ≤ 16`)**, stripping 65K-ceiling `meshlets.maxGroups.x` on NVIDIA RTX 3080 and opens the full capacity of `visPayloadCap = 524 288` clusters without resetting into `GBuffer`.
   -  `vis_resolve.frag`: Full `BK_FOLIAGE` (translucency + `GBufFoliageBit`), `BK_CROWN` (`COLOR_0.a` → `crownOpenness` → `gbufCrownShadeCode` + `GBufCrownBit` + `VF_CROWN_MASK`) and wind motion vectors.
4. **Conservative wind bounds and VSM `mip ≥ 2` cache:**
   - In `cluster_bvh_traverse.comp`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `vis_hiz_retest.comp` added runtime-bounds wind for non-offline `BK_FOLIAGE` and level-by-level filtering VSM (`BK_FOLIAGE` cached `staticPageData` on `mip ≥ 2`updated in `DynamicOverlay` on `mip ≤ 1`).
5. **Disable switch:** `JIVAT_TREE_VISBUFFER=0|1` / `[INTERNAL] treeVisBuffer=0|1` (default `1`).

## 4. Acceptance criteria and measurement budget

### Acceptance criteria
- **Tests CPU/GPU (Mac Metal + CI):**
  - `gothic-cluster-lod-test`: beat roundtrip `ClusterFlagTreeSkin`, 4-level bone rig and proof of conservatism of wind spheres (0 vertices outside bounds in extreme phases `±TreeWindAngleLimit`).
  - `gothic-mesh-impostor-test --gpu`:  `VisBuffer (HW + SW + 2-Pass Hi-Z)` vs straight parity `DrawCommands` for `BK_FOLIAGE` + `BK_CROWN` + `BK_TWO_SIDED` +  `tree_pose.comp` (`MAE ≤ 0,5/255`, `HW vs SW MAE ≤ 0,5/255`, 0 holes, check for scaling motion vectors).
  - `gothic-vsm-grid-test`, `gothic-island-{content,program}-test`, `scripts/check.py run`, `scripts/engine_layers.py`, `scripts/debt.py check --base origin/main` — PASS.
- **Performance and visualization (`ryzen-win`, RTX 3080, `2560×1440` Vulkan):**
  - Dense forest `1 024` fir trees (`perf-trees.bench`): **P50 full-frame (`view-1`) ≤ `8,0 мс`** (closing gate `docs/trees-nanite-plan.md` step 3 and removing blocker `11,90 мс`).
  - Deterministic parity `TREE_VISBUFFER=1` vs `0` (`MAE ≤ 0,5/255` on control frames) and a series of wind frames without cutting off crowns, holes and plumes TAAU.
  - No regression to `NEWWORLD` / `highpoly-84m`.

### Measurement budget (`ryzen-win`, RTX 3080, 1440p)
3–4 × 1 run (`≤ 8` min total):
1. `forest-1024-base` — forest-control (`JIVAT_TREE_VISBUFFER=0`, `JIVAT_VSM_CACHE=0`)
2. `forest-1024-on` — full-way 4 (`JIVAT_TREE_VISBUFFER=1`, `JIVAT_VISBUFFER=1`, `JIVAT_VSM_CACHE=1`)
3. `forest-1024-det-wind` — deterministic parity + series of wind frames for visual acceptance
4. `forest-1024-sw0` (optional) – checking the contribution of the SW raster on the fine geometry of needles (`JIVAT_VISBUFFER_SW_PX=0`)

## 5. Measurement and acceptance results

### 5.1  CPU and GPU contracts Apple M1 Pro (Metal)

| Test | Result | Key metrics |
|---|---|---|
| `gothic-cluster-lod-test` | **PASS** | `digest=0xdd9f85bc5ab1d0c3` (0-bit overhead and zero drift statics); `tree-rig-cluster-pages`: 11 bones, 14 clusters, 8 pages, `maxWindTravel=38,61 см`, 100 % vertices within conservative wind spheres clusters and pages in extreme poses `±TreeWindAngleLimit` |
| `gothic-mesh-impostor-test --gpu` | **PASS (3 047 check-up)** | `.clod` v4 bit-bited roundtrip; rigged 2-sided tree with `foliage` + `two_sided="flip"` + `tree_pose.comp` on Metal: `frontMae = 0,00067/255` (`max=1`), `backMae = 0,00057/255` (`max=1`), **`frontHwSwMae = 0,00000`**, **`backHwSwMae = 0,00000`**, active wind `windDeltaMae = 0,389` (`max=37`), **`vsmCacheMae = 0,00000`** |
| `gothic-vsm-grid-test` | **PASS (74 364 checks)** | 0 cache regression VSM |
| `scripts/check.py run`, `engine_layers.py`, `debt.py check` | **PASS** | 12/12 Python-tests, 0 new breaches of the `platform` layer, techdebt ratchet clean |

### 5.2 Dense forest from 1 024 fir trees on `ryzen-win` (RTX 3080 10 GB, Vulkan)

Stand: `scripts/bench/perf-trees.bench`, 1 024 instance of spruce A with 274 bone rig (`cards-rig.json`, 45 167 triug. / spruce = `46,25M` ex. triug baked `content-convert cook-tree-clod` in `.clod` v4 `1,14 МиБ`, `19` pages `1 000` clusters, `80` nodes BVH, `max_wind = 115,5 см`) in full light (`GI=1`, `VSM=1`, `VsmCache=1`, `RT reflections=1`, `Grass=2`, `MotionBlur=1`). Full Logs and Frames: `D:\gothic-ai\nanite-phase0\runs\p41{,b,c}-*` (Outside git).

#### Gate mode `docs/trees-nanite-plan.md` (`1280×720 → 2560×1440` TAAU, `JIVAT_RENDER_SCALE=0.5`)

| Camera (`perf-trees.bench`) | Party archive 1 (`tree-8ms.md`) | `treeVisBuffer=0` (`OFF`, `DrawCommands`) | **`treeVisBuffer=1` (`ON`, Phase 4 VisBuffer + 2-Pass Hi-Z + `VsmCache`)** | Winning vs `OFF` / vs archive |
|---|---:|---:|---:|---:|
| **`view-1` (inside 1 024 oils)** | `11,90 мс` | `8,76 мс` (`26,32M` trio.) | **`5,94 мс` GPU P50** (`6,11 мс` P95, `2,44M` trio., `wall 8,33 мс` = 120 FPS) | **`−2,82 мс` (`−32,2 %`) / `−5,96 мс` (`−50,1 %`)** |
| **`view-2` (edge of the forest 30 m)** | — | `11,62 мс` (`37,83M` trio.) | **`6,99 мс` GPU P50** (`7,56 мс` P95, `1,76M` triug., `21,5×` less than triuga.) | **`−4,63 мс` (`−39,8 %`)** |
| **`view-3` (100 m)** | — | `12,50 мс` (`45,88M` trio.) | **`9,33 мс` GPU P50** (`2,66M` triug., `17,2×` less than triuga.) | **`−3,17 мс` (`−25,4 %`)** |
| **`view-4` (300 m)** | — | `17,83 мс` (`74,20M` trio.) | **`9,70 мс` GPU P50** (`11,61M` trio.) | **`−8,13 мс` (`−45,6 %`)** |
| **`view-5` (hero-run)** | `10,36 мс` | `6,70 мс` (`12,45M` trio.) | **`6,00 мс` GPU P50** (`6,89 мс` P95, `2,37M` trio., `wall 8,32 мс` = 120 FPS) | **`−0,70 мс` (`−10,4 %`) / `−4,36 мс` (`−42,1 %`)** |
| **Peak VRAM (`nvidia-smi`)** | — | `4 299 МиБ` | **`4 276 МиБ`** | **`−23 МиБ`** |

Breakdown of GPU passes in `view-1` (`5,94 мс` P50, `1280×720 → 2560×1440` TAAU):
- `ClusterTreePose` (1 024 × 274 bone): **`0,155 мс`**
- `VisBuffer-Cull-P1` (4-staged GPU BVH + 2-Pass Hi-Z): **`0,346 мс`**
- `VisBuffer-HW` (2D Mesh Shader, 1- and 2 third-party): **`0,379 мс`**
- `VisBuffer-Resolve` (G-Buffer + `BK_FOLIAGE`/`BK_CROWN` + motion vectors): **`0,316 мс`**
- `VSM-rendering` (`0,308 мс`) + `VSM-dynamic-overlay` (`0,293 мс`) = **`0,601 мс`** (vs. historic `2,882 мс` — **`4,8×` faster**, below budget `≤ 0,80 мс`)
- Other passages of the stage: `GI-Lighting` `0,646 мс`, `Grass` `0,431 мс`, `MotionBlur` `0,282 мс`, `GI-Trace` `0,277 мс`, `DirectSunLight-VSM` `0,166 мс`, `TAAU` `0,131 мс`.

#### Native `2560×1440` (`render scale = 1.0`, `4×` pixels)

| Camera | `treeVisBuffer=0` (`OFF`) | **`treeVisBuffer=1` (`ON`)** | Winning |
|---|---:|---:|---:|
| `view-1` (inside) | `13,01 мс` (`26,34M` trio.) | **`11,24 мс`** (`2,71M` triug, `9,7×` less) | **`−1,77 мс` (`−13,6 %`)** |
| `view-2` (30 m) | `17,46 мс` (`38,94M` trio.) | **`13,22 мс`** (`5,64M` trio.) | **`−4,24 мс` (`−24,3 %`)** |
| `view-3` (100 m) | `18,60 мс` (`46,53M` trio.) | **`15,88 мс`** (`5,58M` trio.) | **`−2,72 мс` (`−14,6 %`)** |
| `view-4` (300 m) | `21,10 мс` (`75,97M` trio.) | **`13,50 мс`** (`12,45M` trio.) | **`−7,60 мс` (`−36,0 %`)** |
| `view-5` (run) | `11,05 мс` (`12,48M` trio.) | `11,38 мс` (`2,56M` trio.) | `+0,33 мс` |
| Peak VRAM | `4 543 МиБ` | **`4 499 МиБ`** | **`−44 МиБ`** |

### 5.3 Defects found and corrected during measurements

1. **Ceiling `meshlets.maxGroups.x = 65 535` on NVIDIA RTX 3080:** first-run `ClusterPagePool` squeeze `visPayloadCap_` up to `65 535`This is why the forest was overflowing with queues VisBuffer and it dumped millions of clusters into `GBuffer` (`43,56 мс`). Switch to 2D Mesh Shader dispatch (`X ≤ 32 768`, `Y ≤ 16`) in `vis_hw_raster.vert`, `cluster_bvh_eval.comp`, `cluster_page_cull.comp`, `vis_hiz_retest.comp` restores full capacity of `524 288` clusters on all GPU.
2. **Excess `HiZ-history` for trees in VisBuffer:** `VisualObjects` continued to induce `clustersMem.setHistoryStatic` for page trees that went into VisBuffer, spending `1,62 мс/кадр` on an empty `HiZ-history-pack-*` over its own 2-pass Hi-Z VisBuffer.  `setHistoryStatic` outage for `usePaged && isVisBufferEligible(...)` lifted this overhead.
3. **Note on 492M-stress `fir-a.firg` imposterless:** the original `fir-a.firg` (480 289 triug./ spruce) has 12 046 blocked vertices therefore, `ClusterLod::buildFoliage` stops at the terminal section of `249 926` triug./el (57 root pages, etc. `256M` triug. even with 300 m without imposter). To use `fir-a.firg` in a mass forest, a long-distance terminal imposter (`> 48` px, D6.6) is already compatible with the standard long-distance imposter `.clod` v4.

### 5.4 Visual inspection (1 024 fir and wind)

![Forest survey from 1024 firs: 30 m and 100 m](forest-1024-overview.jpg)

![Wind animation from inside the forest: t0, t2 and 6x difference |t2-t0|](forest-wind-motion.jpg)

- In surveys (`near-30`, `far-100`) and in the forest (`inside`, `wind-t0..t2`): 0 holes, 0 cut off by wind crowns clear shadows VSM, smooth bone swing of branches and shadows without plumes TAAU.
- **Acceptance result:**  `docs/trees-nanite-plan.md` step 3 (`≤ 8,0 мс` P50  dense forest of 1 024 fir on RTX 3080) **stock-locked `> 2 мс`** (`5,94 мс` GPU P50 from inside `6,00 мс` on run, `6,99 мс` with 30 m).
