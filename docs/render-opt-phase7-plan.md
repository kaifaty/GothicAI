# Phase 7 GPU rendering optimizations and tree architecture after phase 6

Related documents: [phase plan 6](render-opt-phase6-plan.md), [phase report 6](../reports/engine/2026-12-08-nanite-phase6/README.md), [plan Nanite-geometry](nanite-geometry-plan.md), [tree-cluster](trees-nanite-plan.md), [grass-plane](grass-plan.md), [render-card](map/engine-render.md).

## How it works now

###  `main` baseline after Phase completion 6 (`b54fe6347`, PR #2141–#2156)

After closing all five phases of the phase 6 (pre-texture reject `VisBuffer-HW-AlphaTest` + 4 basket `VIS_RESOLVE_FOLIAGE`, half-res `probe_ambient`, RT-GI `GI-Alloc`/`GI-Lighting`, half-res reflection + VSM empty-skip + batching `Update globals`, CPU `encode_record`) in `ryzen-win` (RTX 3080, `2560×1440`, Vulkan, `RT + GI + VSM`, `frameprofile.csv.gpu.csv`) Fresh baseline for 4 scenarios:

| Scene (`2560×1440`, RTX 3080, `b54fe6347`) | Frame P50 (FPS) | GPU P50 | Main passages GPU (P50) | VRAM |
|---|---:|---:|---|---:|
| `highpoly-nanite` `view-1-closeup` (`4 м`, `DISP=1`) | **9,36 ms** (`106,9`) | **9,30 ms** | `VisBuffer-Resolve` **1,36 ms**, `VisBuffer-Disp-HW` **1,06 ms**, `Grass` **0,674 ms**, `DirectSunLight-VSM` **0,549 ms**, `GI-Lighting` **0,541 ms**, `GBuffer` **0,379 ms**, `AmbientLight` **0,252 ms** | `4 984 МиБ` |
| `highpoly-nanite` `view-2-flythrough` (flight) | **11,61 ms** (`86,1`) | **8,35 ms** | `VisBuffer-Resolve+GBuf` **1,141 ms**, `GI-Lighting` **0,563 ms**, `VisBuffer-SW` **0,517 ms**, `DirectSunLight-VSM` **0,393 ms**, `MotionBlur-gather` **0,335 ms**, `VSM-rendering` **0,317 ms**, `VSM-dynamic-overlay` **0,294 ms** | `4 984 МиБ` |
| `highpoly-nanite` `view-3-dense-city` (township) | **9,61 ms** (`104,1`) | **8,86 ms** | `VisBuffer-Resolve+GBuf` **1,702 ms**, `VisBuffer-SW` **0,487 ms**, `DirectSunLight-VSM` **0,455 ms**, `VSM-rendering` **0,413 ms**, `VSM-dynamic-overlay` **0,378 ms**, `GI-Lighting` **0,324 ms**, `Clouds-march` **0,260 ms** | `4 984 МиБ` |
| `highpoly-nanite` **TAAU `0.5`** (`view-1/2/3`) | **8,27–8,33 ms** (`120` cap) | **4,86–4,96 ms** (`~204 FPS`) | `Grass` **0,634 ms** (**#1 passway `view-1`**, 12,8 %), `MotionBlur-gather` **0,341 ms** (`view-2`), `encode_record` **1,30–1,43 ms** | `5 830 МиБ` |
| `perf-harbour-night` `view-1..4` (night-harbour) | **8,31–8,34 ms** (`120` cap) | **5,35–6,61 ms** | `VisBuffer-Resolve` **0,61…0,95 ms**, `VisBuffer-Disp-HW` **0,14…1,01 ms**, `GI-Lighting` **0,42…0,58 ms**, `AmbientLight` **0,24…0,29 ms** | `4 951 МиБ` |
| `perf-trees.bench` `view-1/2/3/5` (`1 024` fir `AlphaTest`) | **12,46–17,46 ms** (`57–80`) | **12,42–17,43 ms** (`view-4`: **6,97 ms**) | `VisBuffer-HW-AlphaTest` **2,49–4,98 ms** (**20–29 %**), `VSM-rendering` **1,12–1,37 ms**, `GI-Lighting` **1,24–1,37 ms**, `VisBuffer-Resolve` **1,07–1,08 ms**, `GI-Trace` **0,92 ms**, `DirectSunLight-VSM` **0,63–0,73 ms**, `Grass` **0,56 ms**, `MotionBlur-gather` **0,54 ms** | `5 584 МиБ` |

### Key remaining bottlenecks in the code

1. **`VisBuffer-HW-AlphaTest` without order in depth (`2,49–4,98 мс` in the forest):**
   -  `Jivat/common/graphics/clusterpagepool.cpp`: `AT1` (`4*cap`) and `AT2` (`5*cap`) are filled in randomly bypassing BVH/pages. A step 6.1a check-in `visBuf64` before the texture sampling (`vis_hw_raster.frag`), distant clusters of crowns are still often eroded earlier than their neighbors and spend TMUAtomics are wasted.
   - Slicing already allocated slices of `AT1` and `AT2` (`visPayloadCap_ = 1 048 576` per slice) into **4 front-back** (`Near → Mid → Far → VeryFar`,  `cap / 4 = 262 144` clusters) are `+0 МиБ` VRAM and `0` additional compute passes.
2. **`Grass` — main pass at TAAU `0.5` (`0,674 мс` nativity / `0,634 мс` TAAU, 94 % vertex-bound):**
   -  `Jivat/shader/grass/grass.vert` (`GRASS_PLAIN` / `GRASS_FLORA`) and `grass_mesh.vert` each frame with `scene.motionVectors != 0` re-run calculates the complete physics of wind and minting (`foliageFrontAt`, `sampleGrassBendGrid`, `bladeTilt`, `bladePoint` / `floraWindVec`) for the past frame - including the root tops (`k == 0`, where `stem == stemPrev == 0`)is, static frames when (wind and rebound haven't changed, and) distant grass grasses (`still == 0`, where `flutter` still counts `2× sin()` and multiplies by `0`).
   - In `grass.vert`, the `bladePoint(tilt, k, nSeg, height)` cycle for multi-segment beams (`Clump3MacroLink = 12` segments/ `111` vertices to the root `Clump3UltraLink = 7`, `Clump3NearLink = 5`) calls `bladeDir()` from `atan/sin/cos` to `12` times to the top in each of the two passes.
3. **`DirectSunLight-VSM` (`0,39–0,73 мс` all daytime scenes):**
   -  `Jivat/shader/virtual_shadow/vsm_sun_shadow.glsl` (common to `direct_light.frag`, water, translucent, and translucent) 4×4 tent PCF performs **17 individual 3D readings `texelFetch(pageTbl, ...)`** and **17 2D-reading `texelFetch(pageData, ...)`** (`34` samples per illuminated pixel).
   - For **95,4 %** pixels, the entire 4×4 window lies on the **same page VSM `128×128`** already found for the central pixel  `zc` — 16 from 17 3D `pageTbl` calls are completely redundant (bitbited `MAE = 0`).
   - In addition, the **75–85 %** of the illuminated pixels are either entirely in the light or entirely in the shadow  4 checks the corners of the `(0,0), (3,0), (0,3), (3,3)` + `lc` window return `lc` and miss the remaining **11 reading `pageData`** (`34 → 6` samples).
4. **`MotionBlur-gather` (`0,34 мс` in `view-2` with native and TAAU `0.5`, `0,54 мс` in `perf-trees/view-5`):**
   -  `Jivat/shader/motionblur/motion_blur_gather.frag` runs at full `2560×1440` output resolution (even at TAAU `0.5`) and always does it with any `maxSpeed >= 0.5 px`  fixed `TAP_PAIRS = 8` (`16` samples of = `32–48` texture readings per pixel), even when the real rate of lubrication is all `1–3 px`.
   - The adaptive number of `tapPairs = clamp(int(ceil(maxSpeed * 0.5)), 2, TAP_PAIRS)` pairs keeps Nyquist's `>= 2×` along the lubrication vector, reducing the samples in `2–4×` while the camera moves smoothly.

### Phase principles 7

- **Parity Vulkan + Apple Silicon Metal:** uniform shaders and team paths for Vulkan and Metal (`JIVAT_MS=1` and `=0`).
- **Strict rolling flags (`env > ini`):** each substep has an independent `JIVAT_*=0|1` / `[INTERNAL]` switch with silence `1`.
- **Clean `platform` layer and debt ratchet:** `scripts/engine_layers.py check --base origin/main --strict` = `0` breach, `scripts/debt.py check --base origin/main` = PASS.
- **Honest budget measurements:** if the step does not give a net gain on RTX 3080 or violates the `TAA=0` (`MAE > 0,5/255`), it is not accepted by default without a user decision.

---

## Phase stages 7

###  7.1 Stage – Quick Point GPU Victory (`DirectSunLight-VSM`, `MotionBlur-gather`, `Grass` VS; experiment `AlphaTest` FTB) — **Wrapped**

- **Goal:** reduce the cost of `DirectSunLight-VSM`, `MotionBlur-gather`, `Grass` and check 4-level Front-to-Back for `VisBuffer-HW-AlphaTest` zero VRAM (`+0 МиБ`) growth and parity `TAA=0` `MAE ≤ 0,5/255`.
- **Implementation and solutions on the steps:**
  1. **7.1a — `VisBuffer-HW-AlphaTest` 4-tier Front-to-Back (DISCOVERED):** tested `ryzen-win` RTX 3080 (`perf-trees.bench`); after elimination of Tier 3 (`AT2 cap/2`, 0 overflow to `GBuffer`) splitting one `dispatchMeshIndirect` to 4 consecutive calls  **`+3,5…+4,1 %` slowdown** on `view-1/5` (after SM normalization) due to wave-drain bubbles and rupture of crown spatial locality. Branch 7.1a pumped.
  2. **7.1b** Grass uses three-point quadrature for long strips and skips redundant motion calculations at the root and in calm conditions.
  3. **7.1c** Sun shadows reuse page lookups and test five taps before the full filter. The GPU test compares against all 16 taps on a separate scene.
  4. **7.1d** Motion blur uses 2–8 sample pairs based on speed. Only the GPU test requests a fixed eight pairs.
- **Modules** include `common/graphics/{motionblur.h,sceneglobals.h,renderer_post.cpp}`, `shader/{grass/grass.vert,grass/grass_mesh.vert,virtual_shadow/vsm_sun_shadow.glsl,motionblur/motion_blur_gather.frag}` and `tests/mesh_impostor_test.cpp`.
- **Acceptance results ([detailed report](../reports/engine/2026-12-08-nanite-phase7/README.md)):**
  - `ryzen-win` RTX 3080 (`2560×1440` Vulkan, `+0 МиБ` VRAM): `DirectSunLight-VSM` **`−20,8…−29,1 %`** in all 11 angles (plus `Translucent −25 %`, `WaterfallMist −22 %`); `MotionBlur-gather` **`−52,3…−53,3 %`** (`−0,186…−0,208 мс`) overflights of the city (Native and TAAU `0.5`) and `−43,5 %` on `perf-trees/view-1`;  GPU P50 decreased by **`−0,13…−0,32 мс`** in native city (`view-2: 9,222 → 8,903 мс`), **`−0,186 мс` (`−3,7 %`)** at TAAU `0.5` (`view-2: 4,998 → 4,813 мс`) and **`−0,41…−0,57 мс`** in dense forest (`view-1: 17,668 → 17,100 мс`, `view-5: 16,426 → 16,013 мс`).
  - Deterministic `TAA=0` parity (`view-1-closeup` `2560×1440`): **`MAE = 0,0854/255`** (`<= 0,5/255`).
  - Apple M1 Pro Metal (`JIVAT_MS=1/0`): `gothic-mesh-impostor-test --gpu` (`Stage 7.1c MAE=0/255`, `Stage 7.1d stillMax=0 / slowMae=0,098/255 / fastMax=0`), `gothic-{vsm-grid,grass,island-content,island-program}-test`, `engine_layers.py --strict` (`0` breach), `debt.py check` — **PASS**.

---

### Stage 7.2 – Display Geometry, `VisBuffer-Resolve` and RT/VSM Forests (plan)

- **7.2a — `VisBuffer-Disp-HW` flat-patch skip + basket `VIS_RESOLVE_DISP`:** skipping flat patch microtessellation (`maxH - minH < eps` over `orm.a`) and offloading `VIS_RESOLVE_HEAVY` ( `−0,4…0,7 мс` potential in `view-1-closeup` and night harbor). The bin is done as `VIS_RESOLVE_RELIEF`, −0.49 ms in `view-1-closeup` ([report](../reports/render-features/2026-12-31-closeup-relief/README.md)). The flat-patch skip is not.
- **7.2b — Rough RT Proxy-BLAS for tree crowns (`GI-Trace` + `GI-Lighting`):** generation/binding of a simplified proxy-BLAS crownless 45k-card `AlphaTest` (potential `−0,6…1,0 мс` woodland).
- **7.2c — `VSM-rendering` + `VSM-dynamic-overlay` (forest):** reduced long-distance clipmap re-drawing with still camera and optimised `VSM-dynamic-overlay` (`0,38 мс` city/ `1,37 мс` forest).

###  7.3 Stage – Overlapping the GPU (`Async Compute`) and half-res effects (plan)

- **7.3a — `Async Compute` in `Tempest` (Vulkan):**  compute-queue + timeline-semaphores for overlapping `GI-Trace`/`GI-Lighting`, `Reflections-trace` and `Clouds-march` with `VisBuffer`/`VSM` graphics passes ( `−1,0…2,0 мс` potential on the whole frame).
- **7.3b — Half-res / temporal `SSAO` and `Clouds-march`:** decrease in `Clouds-march` (`0,26 мс`) and `SSAO` (`~0,25 мс`) under 1440p native.

---

## Tree architecture: strategic choice before 7 breeds

Current fir in `perf-trees.bench` simultaneously **expensive GPU** (`VisBuffer-HW-AlphaTest` **2,49–4,98 ms**, `VSM-rendering` **1,37 ms**, `GI-Lighting` **1,24–1,37 ms**, total `12,4–17,4 мс` for `1 024` trees;) and **visually lagging behind the modern AAA level**.

### Why current trees are both heavy and inexpressible

1. **Problem 45k `AlphaTest`-card:**
   - **Productivity:** the **`41,6 %` clear-pixel** and 15–30 needles have overlapping layers; each layer turns off the Early-Z, multiplies `2×2` quad overdraw on 1–3 px triangles forces RT rays GI/reflections to perform `any-hit` alpha-test and overloads `VSM-rendering`.
   - **Appearance:** flat cards give "paper" edges, hard shadow steps, lack of **Crown Normal Transfer** (normals are not transferred from the spherical / tiered volume of the crown) weak baked intracronal AO in the depth of the branches and monotony without color / dry branch variation in instances.
2. **Problem 480k opaque 3D- needles without voxels:**
   - In `tree-nanite-plan` 100 %, opaque 3D needles appear close-up, but with the usual simplification of triangles (edge collapse) rest on the **`~250 000` tree-triangle** threshold - dissociated micro-needles cannot be drained with ribs without "balding" the crown.

### Two modern AAA approaches (comparison to select up to 7 breeds)

| Criterion | Option A: **UE 5.6+ Nanite Foliage (3D + Voxel Bricks)** *(The Witcher 4 / UE 5.6+)* | Variant B: **Tight-Cutout AAA 3D-paws + Crown Normal Transfer** *(KCD2 / Horizon / Ghost of Tsushima)* |
|---|---|---|
| **A short-term plan (`0–25 м`)** | 100 % opaque 3D needles/leaves via Nanite Assemblies (`0` alpha-test, full Early-Z, microshadows on each sheet) | Volume curved 3D-paws with rigid trimming of the polygon along the contour (**`< 12 %` effulgent**), 0 flat crosses |
| **Mid-range plan (`25–150 м`)** | **Nanite Voxels (`4×4×4` / 64-clutch-mask)**: in `< 1–2 px` triangles collapse into dense voxel bricks with normal and AO (solves the `250k` ceiling triugue. and removes `AlphaTest` forever) | Pure LOD1/LOD2 + `7.1a` Front-to-Back + rough RT Proxy-BLAS (`7.2b`) |
| **Long-range plan (`> 150 м`)** | Ready-made octahedral imposter D6.6 (`6,97 мс` on `1 024` tree) | Ready-made octahedral imposter D6.6 (`6,97 мс` on `1 024` tree) |
| **Image quality** | **Reference next-gen:** zero alpha flicker, live surround light and micro shadows on each leaf all the way to the horizon | **Level KCD2 / Horizon:** soft crown volume due to Crown Normal Transfer, baked deep AO, SSS translucent and per-instance shades |
| **The `1 024` score of the tree (RTX 3080, 1440p)** | **~7–9 ms GPU** (`110–140 FPS`, `0 мс` `AlphaTest`, cheap VSM and RT-GI) | **~9–11 ms GPU** (`90–110 FPS`  `7.1a` + `7.2b` and `< 12 %` empty alpha) |
| **Complexity of implementation** | **High (2–3 weeks R&D in the engine):** offline voxelization of crowns in `.clod` v5 + SW/HW render `4×4×4` voxel bricks in `VisBuffer` + VSM/RT support | **Low (3–5 days in a Blender pipeline):** updating the tree generator (tight-cutout geometry Crown Normal Transfer, vertex AO, variability) on ready-made `.clod` v4 + D6.6 |
| **Dependence on 7 breeds** | Requires a prototype on 1 spruce and extension of the `.clod` format to the generation of the remaining 7 breeds | You can immediately calibrate to 1 spruce (frame comparison + FPS) and replicate to all 7 breeds |

**Decision taken (2026-12-09):** chosen **Option A — Nanite Voxels** (`3D непрозрачные иглы/листья 0–25 м → 4×4×4 Nanite Voxel Bricks 25–150 м → штатный импостор D6.6 > 150 м`). Detailed study of UE 5.6/5.7 standards, Jivat pipeline audit, `.clod` v5,  `vis_voxel_raster` / `vis_resolve` / `vsm_voxel_raster` / greedy-meshed RT Proxy-BLAS, acceptance criteria and the phased roadmap **V1–V5** are fixed in the [research and specification Nanite Voxels](../reports/engine/2026-12-09-nanite-voxels-research/README.md). The generation of the remaining 7 rocks remains on pause until the visual and high-speed acceptance of the pilot spruce at the stage **V4**.

---

## Log

- 2026-12-24 — [Renderer cleanup stage 3](../reports/render-features/2026-12-24-render-audit/README.md#stage-3) retired the three environment and INI overrides. Original measurements below describe the earlier build.

- **2026-12-08:** Fresh `main` (`b54fe6347`) baseline shot on `ryzen-win` RTX 3080 (`2560×1440`) in 4 scenarios (`highpoly-nanite` native and TAAU `0.5`, `perf-harbour-night`, `perf-trees`), recorded the plan of the 7 phase (focus on the 7.1 stage) and strategic comparison of tree architectures (Nanite Voxels vs Tight-Cutout AAA).
- **2026-12-08 (stage 7.1):** Adopted by **7.1c** (`DirectSunLight-VSM` same-page + 5-tap early-out: `−20,8…−29,1 %` in all 11 angles + `Translucent −25 %`, `WaterfallMist −22 %`), **7.1d** (`MotionBlur-gather` adaptive `tapPairs`: `−52,3…−53,3 %` on city overflights and `−43,5 %` on `perf-trees/view-1`) and **7.1b** (`Grass` VS fast-paths: neutral on RTX 3080, `0` regressions); experiment **7.1a** (4-tier Front-to-Back `VisBuffer-HW-AlphaTest`) showed `+3,5…+4,1 %` slows down on `view-1/5` without overflow and pumped out. Parity `TAA=0` `MAE = 0,0854/255`, Metal `MS=1/0` PASS. [Report 7.1](../reports/engine/2026-12-08-nanite-phase7/README.md).
- **2026-12-09 (tree-line — V0):** Users chose **Option A (Nanite Voxels)**. A study of UE 5.6/5.7 standards and an audit of Jivat code, issued by [ `.clod` v5 specification and plan V1–V5](../reports/engine/2026-12-09-nanite-voxels-research/README.md) (`ClusterFlagVoxel = 8u`, `4×4×4` bricks up to `64` per cluster under 6-bit `primId`, `vis_voxel_raster.comp` Vulkan+Metal, `vsm_voxel_raster` + `VsmCache`, opaque greedy-meshed RT Proxy-BLAS).
- **2026-12-09 (Nanite Voxels — stage V1):** Implemented offline voxelizer [`ClusterVoxels`](../Jivat/common/graphics/mesh/clustervoxels.h) (3-axis Beer-Lambert voxelization with the preservation of the lumen at the brick level Toksvig-roughness, cutting off the rough leaf triangles at the threshold of `V0` for an accurate `errorCm = voxelSize0`, 4-level DAG `V0..V3` with insulation  greedy-meshed and RT Proxy-BLAS),  `ClusterFlagVoxel` / `PageFlagVoxels` codec in `ClusterPages`,  `.clod` v5 (`VoxelVersion = 5`, `PagedFlagVoxels`) in `MeshClusterLod`, integration into `ClusterPagePool::decodeRootProxyGraph` and `content-convert cook-tree-clod --voxels`.  `gothic-cluster-voxels-test` (`185` clusters `1` Root Page, `V0 toneDiff = 0,078 %`, bitwise determinism, `0` holes on root-only fallback), `gothic-cluster-lod-test`, `gothic-mesh-impostor-test --gpu`, `gothic-island-{content,program}-test`, `engine_layers.py --strict`, and `debt.py check`.
- **2026-12-09 (Nanite Voxels — stage V2):** Implemented GPU pipeline `VisBuffer-Voxel` ( [`cluster_voxel_decode.glsl`](../Jivat/shader/materials/cluster_voxel_decode.glsl), compute rasterizer [`vis_voxel_raster.comp`](../Jivat/shader/materials/vis_voxel_raster.comp) for Vulkan 64-bit `atomicMax`  Apple Metal 32-bit 2-passage with fast + cooperative 64-streaming parsing `> 64 px²` and 12-step 3D DDA over `uvec2 occMask`, routing `(cFlags & 8u)` to `visDrawIndirect[52..55]` / `7`, `VIS_ID_VOXEL_BIT = 0x40000000u` → basket `VIS_RESOLVE_FOLIAGE`, zero-texture-fetch decoder with `TreePose` wind and `outMotion` in `vis_resolve.frag`, rollback flag `JIVAT_NANITE_VOXELS=0|1` / `[INTERNAL] naniteVoxels=1`). Passed `gothic-vis-voxel-gpu-test` on Apple M1 Pro Metal (`MS=1/0`, `--check-switch sw-off`, `--check-switch voxels-off`, `63/51/44` Prov.: L0→V0.V3 transition, green channel parity `91 vs 92`, cooperative large bricks `2 926 px`, strict order of depth voxel voxel and HW wall voxel, skeletal wind,) `spirv-val --target-env vulkan1.2` (includes the. `vis_voxel_raster64.comp.sprv`), `gothic-mesh-impostor-test --gpu` (`84 179` ) `gothic-cluster-{voxels,lod}-test`, `gothic-island-{content,program}-test`, `engine_layers.py --strict` (`0` violations) and `debt.py check`.
- **2026-12-09 (Nanite Voxels — stage V3):** Implemented shadow `VSM-Voxel` + integration with `VsmCache` and guaranteed opaque RT Proxy-BLAS:  `vsmVoxelClusters[]` / `vsmVoxelInd[]` in `ClusterPagePool`, transferring the flag of voxels to a 16 (`65536u`) bit without collision with `vsmCasterMask` (12.13), routing to `cluster_bvh_eval.comp` and `cluster_page_cull.comp`, raster [`vsm_voxel_raster.{vert,mesh,frag}`](../Jivat/shader/virtual_shadow/vsm_voxel_raster.vert) (`MS=1` mesh- shader `4` WG/cluster and `MS=0` VS recoil Sun ortho + Omni projective, `layout(depth_less)` with Early-Z, fast-path `<= 2,2` Texel and 12-Step 3D DDA), account for dynamic tiles in [`vsm_page_prepare.comp`](../Jivat/shader/virtual_shadow/vsm_page_prepare.comp) and `renderer_vsm.cpp`, and forced `Material::Solid` / `CM_Opaque` (`0` any-hit) for `pagedAsset->hasVoxels` in `RtScene::setSlot`. Complete 5-mode matrix `gothic-vis-voxel-gpu-test` (`MS=1`, `MS=0`, `CLUSTER_BVH=0`, `sw-off`, `voxels-off`) on **both-test bench** — **RTX 3080 Vulkan 64-bit** (`80/62/54` prov `VsmCache` `521 → 0` Din. pairs of static and `521 → 132` wind parity of `MS=1/0/BVH=0`) and **Apple M1 Pro Metal** (`80/62/54` prov., `169 → 1..5` statics and `169 → 47` wind) `spirv-val` Vulkan 1.2, `gothic-mesh-impostor-test --gpu` (`84 179`), `gothic-cluster-{voxels,lod}-test`, `gothic-island-{content,program}-test`, `engine_layers.py --strict` (`0` violations) and `debt.py check`.
- **2026-12-31 (stage 7.2a, the bin, [#2393](https://github.com/kaifaty/GothicAI/issues/2393)):** Displaced stone and projected relief left `VIS_RESOLVE_HEAVY` for Bin 6 `VIS_RESOLVE_RELIEF`, the surface code plus displacement without the tree code. `VisBuffer-Resolve` in `view-1-closeup` 2.30 → 1.81 ms with the same picture. Bin 1 keeps the materials that need the tree code together with the surface or displacement code. [Report](../reports/render-features/2026-12-31-closeup-relief/README.md).
