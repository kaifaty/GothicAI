# Phase 6 rendering optimizations after Nanite phases 0–5

Related documents: [plan Nanite-geometry](nanite-geometry-plan.md), [phase plan 5](render-opt-next-plan.md), [phase report 5](../reports/engine/2026-12-07-nanite-phase5/README.md), [modern-level graphics](graphics-plan.md), [tree-cluster](trees-nanite-plan.md), [render-card](map/engine-render.md).

## How it works now

### Baseline after Phase completion 5 (`main`, PR #2122, #2125, #2129, #2133, #2134)

After completion of the 0–5 (2-pass Hi-Z `VisBuffer` HW/SW + `pagedPullPosition()`, 4× multi-patch display static solar cache and omni-lamp VSM persistent `pageData`,  `64/32/16` tile binning `vis_resolve`, `T_LANDSCAPE` in `VisBuffer` opt-in, `AlphaTest` + `BK_HASHED_ALPHA` in `VisBuffer` and `.clod` v4   D6.6 impostor) basic geometry ceased to be the main bottleneck in the city and on distant plans.

Profiling on `ryzen-win` (RTX 3080, native `2560×1440`, Vulkan, full GPU-timers `frameprofile.csv.gpu.csv` and CPU-zones `frameprofile.csv`) reveals 5 new dominant items of the staff budget:

| Scene (`2560×1440` nativity, RTX 3080) | GPU P50 | Main remaining passages GPU (P50) | CPU (`tick` + `encode`) |
|---|---:|---|---:|
| `highpoly-nanite` `view-1-closeup` (`4 м`, `DISP=1`) | **10,63 ms** | `VisBuffer-Resolve` **1,42 ms** (13,3 %), `VisBuffer-Disp-HW` **1,07 ms** (10,1 %), `Grass` **0,70 ms**, `GI-Lighting` **0,64 ms**, `AmbientLight` **0,62 ms**, `DirectSunLight-VSM` **0,58 ms**, `GI-Alloc` **0,26 ms** | `~5,3 мс` (`encode 3,08 мс`) |
| `highpoly-nanite` `view-2/3` (city) | **10,08 / 10,80 ms** | `GBuffer` **1,12 / 1,66 ms**, `VisBuffer-SW` **0,54 / 0,81 ms**, `GI-Lighting+Alloc` **0,97 / 0,73 ms**, `DirectSunLight-VSM` **0,42 / 0,50 ms**, `AmbientLight` **0,41 / 0,48 ms**, `Update globals` **0,47 / 0,50 ms**, `VSM-dynamic-overlay` **0,33 / 0,44 ms**, `VSM-static-dirty` **0,22 / 0,28 ms** | `tick 2,58 мс` + `encode 2,69 мс` (`encode_record 2,03 мс`, `parallel_animation 0,82 мс`) |
| `perf-harbour-night` `view-1..4` (night-harbour) | **5,88…7,08 ms** | `VisBuffer-Resolve` **0,61…0,96 ms** (10–16 %), `GI-Lighting+Alloc` **0,72…0,93 ms** (12–15 %), `AmbientLight` **0,43…0,48 ms**, `VisBuffer-Disp-HW` **0,14…1,02 ms**, `WetSurfaces` **0,12 ms**, `LightFog-apply` **0,11 ms** | `tick 1,3…2,1 мс` + `encode 2,0…2,3 мс` |
| `perf-trees.bench` `view-1/2/3/5` (`1 024` oil `AlphaTest`) | **14,00…21,21 ms** (`view-4`: **7,57 ms**) | `VisBuffer-HW-AlphaTest` **2,68…6,48 ms** (**19–31 %**), `GI-Lighting+Trace+Alloc` **0,96…3,11 ms** (**13–16 %**), `VisBuffer-Resolve` **0,31…1,43 ms**, `Reflections+SurfaceRefl-trace` **1,70 ms** (`view-3`), `DirectSunLight+Ambient` **1,02…1,45 ms**, `VSM-dynamic-overlay` **0,26…0,55 ms** | `encode ~2,4 мс` |

### Key bottlenecks in the code

1. **`VisBuffer-HW-AlphaTest` and `VIS_RESOLVE_HEAVY`:**
   -  `Jivat/shader/materials/vis_hw_raster.frag` (`-DATEST`) is first performed with anisotropic `texture(sampler2D(textureMain[tId], ...))`, and then `zbuffer`, current `depthKey` in `visBuf64[pixIdx]` not checked before texture sampling at all. In 15–30 overdrow layers, 70–85 % of texture readings go to waste behind an already recorded near needle.
   - Small ones (`1–4 px`) triangles `AlphaTest` go through HW-mash shader with `2×2` quad overdraw (`4×` extra samples) a with `> 524 288` clusters (`DefaultVisPayloadCap`) on `view-3/4` without impostors, transfusion occurs in the `GBuffer`.
   - In `Jivat/shader/materials/vis_tile_classify.comp` 4-I (already allocated in `visTileCounts`/`visTileLists`), the basket is not occupied foliage (`rigPoseRef != 0`, `BK_FOLIAGE`, `BK_CROWN`) and /POM display are all in one heavy uber- shader `VIS_RESOLVE_HEAVY` (`1,42 мс` in `view-1-closeup` wood).
2. **Double reading of G buffer in `DirectSunLight-VSM` + `AmbientLight`:**
   -  `Jivat/common/graphics/renderer.cpp:1037-1044` `drawShadowResolve()` and `drawAmbient()` are already in a row inside **one-off** `Tempest` render pass (`sceneLinear`, `{zbuffer, Tempest::Readonly}`), but as two separate fullscreen triangles (`renderer_lighting.cpp`, `renderer_gi.cpp`). Both read `gbufDiffuse`, `gbufNormal`, `gbufOrm`, `zbuffer` (`~150 МБ` traffic VRAM on 1440p), double unpack the normal//wetness position and perform RMW blending in the `sceneLinear`.
3. **Excessive work RT-GI (`GI-Alloc` + `GI-Lighting`):**
   - In `Jivat/common/graphics/renderer_gi.cpp:524, 547`, both `probeVote` and `probeAlocation` passes run on **full-screen resolution `sceneDepth.size()`** (`3,69M × 2 = 7,37M` streams frame-by-frame 1440p) for the sparse mesh of probes by step `25 см…8 м`.
   - In `renderer_gi.cpp:611-644` `probeRelight` dispatches rays across all `gi.maxProbes` slots (including inactive/out of sight) a the `relitPeriod` formula reduces the period with `8 → 4` during FPS drawdown – doubling the load of RT-GI in heavy frames of the forest.
4. **Full-permitted reflections, empty VSM passages and `Update globals`:**
   -  `Jivat/common/graphics/renderer_reflections.cpp:80-119, 205-250` `SurfaceRefl-trace` (`0,63 мс`) and `Reflections-trace` (`1,07 мс`) trace 1 beam for each full-resolution pixel `2560×1440` into `RGBA16F` buffers, although temporal accumulation is already running right behind them (`Pass 2`).
   -  `Jivat/common/graphics/renderer_vsm.cpp:391-407` `VSM-static-dirty` (`0,17–0,28 мс`) runs `visibilityVsm` + `drawVsm` even at zero dirty pages  `copyVsmFrame` is performed independently of `vsmStatsFrames`.
   - In `Jivat/common/graphics/sceneglobals.cpp:489-501` and `visualobjects.cpp:1208-1215`, a series is performed under the `Update globals` (`0,47–0,50 мс` in the city)  `copyBuf` compute Dispatch and `commit()` with barriers at the beginning of the frame.
5. **CPU `encode_record` (`2,0–2,6 мс`) bottom `120+ FPS` / TAAU:**
   - When TAAU (`6–8 мс` GPU) is turned on and on GPU  RTX 4080+ recording of render commands (`encode_record`) and remaining non--indirect draw calls become the FPS ceiling in the city.

### Principles of the plan

- **Parity Vulkan + Apple Silicon Metal:** each optimization saves work paths on both platforms and does not break TBDR render pass  Metal.
- **Strict rolling flags:** every new optimization has a `JIVAT_*` / `[INTERNAL]` switch with `env > ini` priority and automatic rollback.
- **Simulation invariant:** all changes remain in the `platform` (`scripts/engine_layers.py --strict` = `0` violations), maintaining 100 % bit parity of the simulation.
- **Measurement budget:** 3–5  1 run on `ryzen-win` (RTX 3080, 1440p) + deterministic parity (`TAA=0`, `MAE ≤ 0,5/255`) + `gothic-mesh-impostor-test --gpu` on Apple M1 Pro Metal (`JIVAT_MS=1` and `=0`).

---

## Optimizing the Phase 6

###  6.1 — `VisBuffer-AlphaTest` (pre-texture reject + SW Compute AlphaTest) and 4 basket `VIS_RESOLVE_FOLIAGE` — **Wrapped**

- **Goal:** cut `VisBuffer-HW-AlphaTest` in forests (`2,68…6,48 мс`) and offload `VisBuffer-Resolve` (`1,42 мс` in `view-1` forests and `view-1-closeup`).
- **Modules:** `Jivat/shader/materials/{vis_hw_raster.frag,vis_sw_raster.comp,vis_tile_classify.comp,vis_resolve.frag,cluster_bvh_common.glsl,cluster_bvh_eval.comp,cluster_page_cull.comp,vis_hiz_retest.comp}`, `Jivat/common/graphics/{visbuffer.*,clusterpagepool.*,shaders.*,renderer_settings.cpp}`, `Jivat/shader/CMakeLists.txt`.
- **Implementation and decision on the steps:**
  1. **6.1a — Pre-texture depth/VisBuf64 reject (`JIVAT_VISBUFFER_ATEST_EARLY_REJECT=1`) + lineage (`visPayloadCap_`):**  `vis_hw_raster.frag` (`-DATEST`) Early `zbuffer` + `visBuf64` (Vulkan) / `visDepth32` (Metal) before texture sampling; `visPayloadCap_` increased to `1 048 576` at `clusterPoolMb ≥ 256` (`JIVAT_VIS_PAYLOAD_CAP`), which removed the overflow of the `view-3/4` forest back into the forest `GBuffer`.
  2. **6.1b — SW Compute AlphaTest (`vis_sw_raster_at64.comp` / `vis_sw_raster_at32_{depth,id}.comp`, `JIVAT_VISBUFFER_ATEST_SW=0` opt-in, `_PX=16`):** code and GPU tests implemented and verified (`MAE = 0` on Metal/Vulkan), but the measurement on RTX 3080 (`perf-trees.bench`) showed a clean slowing `+0,133…+0,443 мс` against HW Mesh Shaders + TMU with 6.1a, the switch is then installed in the default **`0` (opt-in)**.
  3. **6.1c — 4-I'm a basket `VIS_RESOLVE_FOLIAGE` (`JIVAT_VIS_FOLIAGE_BIN=1`):**  `TILE_FOLIAGE_BIT = 8u` is used in `vis_tile_classify.comp` and facilitated `VIS_RESOLVE_FOLIAGE` permutation is collected `vis_resolve.frag`.
- **Acceptance results ([detailed report](../reports/engine/2026-12-08-nanite-phase6/README.md#61--visbuffer-alphatest-and-4-basket-vis_resolve_foliage)):**  `ryzen-win` RTX 3080 `perf-trees.bench` (`1440p`) — `−1,674 мс` (`−8,5 %`, `view-1`) and `−1,467 мс` (`−8,1 %`, `view-5`), `VisBuffer-HW-AlphaTest` `−20,6…−20,8 %`, `VisBuffer-Resolve` `−19,0…−22,6 %`, `GBuffer` `view-3` `−0,725 мс` (0 overflow); `highpoly-nanite.bench` — `0` regression (`10,011 / 9,460 / 10,122 мс`); Metal `gothic-mesh-impostor-test --gpu` (`MS=1/0`, `3 097` prairie.) — PASS.

---

###  6.2 — Half-Res `probe_ambient` and joint double-sided apsemble (turn after experiment `OpaqueLighting`) — **Wrapped**

- **Goal:** reduce the cost of diffuse sampling of GI probes in `AmbientLight` (`0,37–0,65 мс` in `1440p`) on `29–39 %` without loss of quality at depth/normal boundaries and without regression SM occupancy.
- **Negative result of the original idea `OpaqueLighting` (`DirectSunLight-VSM` + `AmbientLight`):**  `ryzen-win` RTX 3080 (`1440p`) combined uber shader `opaque_lighting_vsm_probes_orm` slows down lighting in all 8 angles (`+5,7…+13,2 %`, `+0,043…+0,178 мс`; `perf-trees/view-1`  `1710 MHz`: `1,346 → 1,523 мс`, `GPU Total 18,739 → 19,426 мс`) due to increased VGPR pressure (SH-massives `sh[7]` + VSM) and falls occupancy, while the second reading G-buffers in a separate `AmbientLight` already hitting L2-cache. Branch `OpaqueLighting` dropped in favor Half-Res `probe_ambient`.
- **Modules:** `Jivat/common/graphics/{giambienthalfres.h,renderer.h,renderer_settings.cpp,renderer_gi.cpp,renderer.cpp,shaders.{h,cpp}}`, `Jivat/common/settings.cpp`, `Jivat/shader/lighting/rt/{probe_ambient_common.glsl,probe_ambient_half.comp,probe_ambient_apply.frag,probe_ambient.frag}`, `Jivat/shader/CMakeLists.txt`.
- **Implementation:**
  - `probe_ambient_half.comp` (`ceil(W/2) × ceil(H/2)`, `GI-Ambient-Half`  `LightingPrep` at `cmd.setFramebuffer({})`) selects the nearest non-heavenly pixel of the `2×2` quad, stores values in units `probeStoreScale` inside `RGBA16F` (excluding FP16 overflow at `> 65504` brightness), certainly counts `skyVisibilitySum` and writes `halfDiffSky` (`RGBA16F`), `halfDepth` (`R32F`), `halfNormal` (`R32U`), `halfFolCrown` (`RGBA16F`).
  - `probe_ambient_apply.frag` (in the existing `sceneLinear` `Tempest::Readonly` render pass) does 4-tap depth (`sigma = 6 %`) + normal (`ndot^8`) joint bilateral upsample with `bestTap` Fallback multiply by `1 / probeStoreScale` strictly after the apsemplate and evaluate the full-permitted BRDF (`contactAo`, `hair`, `eye`, `skin`, `ownMaterial`, `wetCoat`, `cloth`, `crownThrough`, `emissive`).
  - Switcher: `JIVAT_GI_AMBIENT_HALF_RES=0|1` / `[INTERNAL] giAmbientHalfRes=0|1` (default `1`, `override > env > ini`; `=0` returns `probe_ambient.frag`).
- **Acceptance results ([report 6.2](../reports/engine/2026-12-08-nanite-phase6/README.md#62--half-res-probe_ambient-and-joint-double-sided-apsemble)):**  `ryzen-win` RTX 3080 (`1440p`) acceleration Ambient pass was **`−29,3…−38,6 %`** (**`−0,113…−0,249 мс`**, `1,41×…1,63×`) in all 8 angles (`highpoly-nanite`: `0,583 → 0,400 / 0,385 → 0,272 / 0,450 → 0,308 мс`; `perf-trees`: `0,625 → 0,389 / … / 0,645 → 0,396 мс`); deterministic parity `TAA=0` (`view-1-closeup`): **`MAE = 0,383/255`** (`<= 0,5/255`), zero halo on pine needles/walls; Apple M1 Pro Metal (`JIVAT_MS=1/0`) `gothic-mesh-impostor-test --gpu` (`51 510`  `flatMae = 0,000326`, `edgeMaxErr = 0,000977`, `0` NaN/Inf) and all unit tests — PASS.
---

###  6.3 – Optimization of RT-GI (`GI-Alloc` + `GI-Lighting` + stable ray budget) — **Wrapped**

- **Goal:** reduce the total cost of `GI-Alloc + GI-Trace + GI-Lighting` (`0,73…3,11 мс`) on **`−0,5…1,4 мс`** in all scenes (especially in the woods and night harbor).
- **Modules:** `Jivat/common/graphics/{giopt.h,renderer.h,renderer_settings.cpp,renderer_gi.cpp}`, `Jivat/common/settings.cpp`, `Jivat/shader/lighting/rt/{probe_common.glsl,probe_allocation.comp,probe_aux.comp,probe_lighting.comp}`.
- **Implementation:**
  1. **6.3a — Checkered (2×2 jittered) `GI-Alloc` (`JIVAT_GI_ALLOC_STRIDE=1|2` / `[INTERNAL] giAllocStride=2`, `env > ini`):** `probeVote`  `probeAlocation` is launched on `ceil(W/2) × ceil(H/2)` with a shift of `(frameId & 1u, (frameId >> 1u) & 1u)` (`tidSh == 0xFFFFFFFFu` guard on tiles outside the odd edge) and automatic full-screen warming up when `restart || lightReset || !camHistory.continuous`.
  2. **6.3b — Active-probe indirect `GI-Lighting` stable `relitPeriod` (`JIVAT_GI_ACTIVE_DISPATCH=0|1`, `JIVAT_GI_STABLE_RELIT=0|1`, default `1`):** `probeMakeHash` / `probeMakeHashOrdered` insert all living probes into `hashTable` and simultaneously form compact `gi.activeProbes` with 3 indirect commands (`relightCmd`, `relightNewCmd`, `lightingCmd`, cap `65535u` + stride cycles with uniform `barrier()`), a `computeRelitPeriod` holds the `8u` floor without doubling the rays when FPS draws down with precision `alpha = 1 - exp(-dt / giTau)`.
- **Acceptance results ([report 6.3](../reports/engine/2026-12-08-nanite-phase6/README.md#63--optimize-rt-gi-gi-alloc--gi-lighting--stable-relitperiod)):**
  - On `ryzen-win` RTX 3080 (`1440p` nativity) `GI-Alloc` Accelerated to **`−48,5…−57,1 %`** (`−0,112…−0,163 мс`) in all 12 angles; `GI-Lighting` on **`−8,6…−22,9 %`** (`−0,055…−0,274 мс`);  `perf-harbour-night` GPU Total is reduced in all 4 species **`−0,174…−0,239 мс`** (`−2,5…−3,9 %`);  `perf-trees` `view-5` total GI **`−1,104 мс`** (`GI-Trace −40,7 %` / `−0,657 мс`), GPU Total **`17,697 → 16,984 мс` (`−0,713 мс`, `−4,0 %`)**; deterministic `TAA=0` (`view-1-closeup`): **`MAE = 0,228/255`** (`<= 0,3/255`).
  - Convergence day-night (`JIVAT_GI_JUMP_RESET=0`): `60 FPS` (`dt = 16,67 мс`, `<= 1,1 с`) and visual sequence `hut`/`cave` (`30 FPS` `dt = 33 мс`, ~`1,9–2,0 с` field `relitPeriod = 8u`).
  - The `60 FPS` contract of `gothic-mesh-impostor-test --gpu` goes over the real sunset (21:25 → 21:34 → 21:43, `Sky::updateLight` sets the sun at 21:33) in steps below the 10 minutes that light the probes anew. It measures only the prop in the centre, demands that the day's light is still seen on it right after the step (over 10 %) and that it is within 10 % of the steady night in 66 frames. It runs only on a device with ray queries.
  - Apple M1 Pro Metal (`JIVAT_MS=1/0`): `gothic-mesh-impostor-test --gpu` (`53 147` prov.), `gothic-{cluster-lod,vsm-grid,island-content,island-program}-test`, and `1 808` boundary sample Challenger — **PASS**.

---

###  6.4 — Half-res / Checkerboard reflection (`Reflections-trace` + `SurfaceRefl-trace`), GPU-skip is empty VSM and `Update globals` — **Wrapped**

- **Goal:** cut **`−0,7…1,5 мс`** in water/wet surface scenes (`view-3` forest, harbor, rain) and accelerate `VSM-static-dirty` / `Update globals`.
- **Modules:** `Jivat/common/graphics/{globalsopt.h,reflections.h,vsmcache.h,renderer.{h,cpp},renderer_settings.cpp,renderer_reflections.cpp,renderer_vsm.cpp,shaders.{h,cpp},sceneglobals.cpp,lightgroup.cpp,clusterpagepool.{h,cpp},drawcommands.{h,cpp},visualobjects.{h,cpp},worldview.{h,cpp}}`, `Jivat/common/settings.cpp`, `Jivat/shader/CMakeLists.txt`, `Jivat/shader/copy_globals.comp`, `Jivat/shader/lighting/rt/surface_reflection*`, `Jivat/shader/water/water_reflection*`, `Jivat/shader/virtual_shadow/vsm_omni_cache_sync.comp`.
- **Implementation:**
  1. **6.4a — Half-Res 2×2 rotating (`JIVAT_REFL_HALF_RES=0|1` / `[INTERNAL] reflectionsHalfRes=1`):** `SurfaceRefl-trace`  `Reflections-trace` ( `-DHALF_RES` variants for `MS=1` and `MS=0`) traced to `ceil(W/2) × ceil(H/2)` phase shift on `surfaceRefl.frame` / `waterRefl.frame` (`TAA=0`-independently); `Pass 2` (`*_taa.frag`) keeper `history[0/1]`Recovers missing pixels 4-tap depth/normal bilateral `resolveRepPx` without leaks on the banks/edges of materials and softens variance clamp on static mirrors (`roughness < 0.10`), and `water_reflection_apply.frag` scales `rayT` over the `rawSz != fullSz`.
  2. **6.4b — GPU-skip empty `VSM-static-dirty` + conditional `copyVsmFrame` (`JIVAT_VSM_EMPTY_SKIP=0|1` / `[INTERNAL] vsmEmptySkip=1`):** `vsm_omni_cache_sync.comp` (after `memoryBarrierBuffer(); barrier();`) fills in the 28 word `vsm.cacheDraw` indirect-commands `{0, 1, 1, 0}` with `dirtyVsm.header.pageCount == 0`, translating `vsmVisibilityPass`, `vsmCullMeshlets` single-battle `ClusterPagePool::cullVsm` (BVH and flat `CBVH=0`) on `dispatchIndirect` with unconditional `vsmPackDraw0`; both `copyVsmFrame` calls are protected `if(settings.vsmStatsFrames)`.
  3. **6.4c — Batching and profiling `Update globals` (`JIVAT_GLOBALS_BATCH=0|1`, `JIVAT_GLOBALS_PROFILE_MARKERS=0|1`):** combining 5× `copyBuf` for `uboGlobal[0..4]` into one compute `copy_globals.comp`, replacement of the PCIe CPU zero-upload `pagePriorityGpu_` quarter-frame `ClusterPagePool::prepareFrame` on GPU `visClear` (`alignedClearBytes` + `feedbackScratch_` reuse),  staging buffer in `DrawCommands::commit` and optional markers `Globals-{ubo,lights,clusters,instances,drawcmd,buckets,clusterpool,visibility0}`.
- **Acceptance results ([report 6.4](../reports/engine/2026-12-08-nanite-phase6/README.md#64--half-res-reflection-gpu-skip-vsm-and-batching-update-globals)):**
  - `ryzen-win` RTX 3080 (`1440p` nativity:)on the water-forest scene `perf-trees/view-3` `Reflections-trace` **`1,059 → 0,388 мс` (`−63,3 %`)**, `SurfaceRefl-trace` **`0,620 → 0,327 мс` (`−47,3 %`)**, total reflections **`−0,830 мс` (`−43,8 %`)**, **GPU Total `15,858 → 15,084 мс` (`−0,773 мс`, `−4,9 %`)**; in `highpoly-nanite/view-3` `Reflections-trace −57,9 %`, `SurfaceRefl-trace −43,2 %`; in `perf-harbour-night` `Reflections-trace −70,4…−70,8 %`, `VSM-static-dirty −17,1…−20,0 %`, `Update globals −4,9…−14,0 %` (`Globals-ubo = 0,0031 мс`, `Globals-clusterpool = 0,0000 мс` med); savings on semi-permitted `RGBA16F` `raw`-buffers `−21,1 МиБ` pass.
  - Deterministic parity `TAA=0` (`view-1-closeup`): **`MAE = 0,114/255`** (`<= 0,5/255`).
  - Apple M1 Pro Metal (`JIVAT_MS=1/0`): `gothic-mesh-impostor-test --gpu` (`71 616` )prov `gothic-vsm-grid-test` (`79 159` prairie.), `gothic-{cluster-lod,island-content,island-program}-test`, Challenger (`MS=1/0` odd `65×33`/`1×1` + stationary/multi-chunk VSM + canary `visClear`) — **PASS**.

---

### Stage 6.5 — CPU `encode_record` (`1,28–1,40 мс` at TAAU `0.5`) and tail-transfer

- **Status:** **finished (CPU `encode_record`, 6.5a+6.5b); 7 the remaining tree species are deposited (there are no original Blender models in the repository, except for spruce A `fir`).**
- **Switches (`override > env > ini`, all default on-switches except markers):**
  - `JIVAT_ENCODE_BATCH=0|1` / `[INTERNAL] encodeBatch=1`
  - `JIVAT_ENCODE_PROFILE_MARKERS=0|1` / `[INTERNAL] encodeProfileMarkers=0`
  - `JIVAT_VK_ENCODE_BATCH=0|1` (env, default `1`, layer Vulkan in `Tempest`)
- **Modules:** `Jivat/common/graphics/{encodebatch.h,drawcommands.{h,cpp},treeboughrender.cpp,clusterpagepool.{h,cpp},visbuffer.{h,cpp},renderer.{h,cpp},renderer_settings.cpp,renderer_vsm.cpp,renderer_post.cpp,shaders.{h,cpp},worldview.cpp}`, `Jivat/common/graphics/pfx/{pfxobjects.{h,cpp},pfxbucket.{h,cpp}}`, `Jivat/common/graphics/grass/grassfield.h`, `Jivat/common/{settings.cpp,frameprofile.{h,cpp}}`, `Jivat/shader/{CMakeLists.txt,virtual_shadow/vsm_cache_reset.comp}`, `Jivat/lib/Tempest/Engine/gapi/{resourcestate.{h,cpp},vulkan/{vpoolcache.{h,cpp},vcommandbuffer.{h,cpp},vpushdescriptor.cpp,vtexture.{h,cpp}}}`.
- **Implementation:**
  1. **6.5a (CPU-batching teams and profiling):** `EncodeBatchOpt` + pre-baked `BakedDrawTable`/`historySlices[3][2]` tables determined by `pipeSortKey` with preservation  `Ghost`/`AdditiveLight`/`Transparent`, deduplication of `PassBindState` (with correct correctness  `bindless ↔ !bindless` and `sharesImpl` transitions) and `PfxObjects`/`PfxBucket` (`PfxBindState` without `L_Pfx`/`pushData`), omission of empty `"Grass"` markers and 8 optional CPU zones `Encode{HiZ,Vsm,VisBuffer,GBufferDraws,GrassDraw,PfxDraw,PreShadow,LightingInner}`.
  2. **6.5b (deep optimization of measured hotspots `p65-hp-prof`):** diagnostics on 8 subzone showed that `DrawCommands`+`PFX` occupy only `0,060 мс` at `encode_record_ns = 1,518 мс`, so real sources are optimized `ClusterPagePool::prepareFrame` (constant scratch vectors 64-bit scanning `feedbackScratch_`, `O(log N)` `assetPageRanges_`,  `uploadStaging_[fi]`/`uploadSlotStaging_[fi]`, linear `groupActiveInstances` and single `cullBindingsSnapshot`), pass of dead `VisBuffer-Disp-SW` ×2 at `dispSwPx <= 0.f`, merging `VSM-cache-sync` into `vsm_cache_reset.comp`, convolution of empty `Reactive-clear` into `HairOIT-Resolve`/`Translucent`,  Vulkan fast-paths in `Tempest` (`VCommandBuffer` L1 cache of bindless descriptors with `VPoolCache::epoch`, inline `labelBuf[48]` in `VFrameProfileQueries::Region`, `VPushDescriptor::write()` without stack zeroing lock-free `VTexture::mipViews` and per-target stage masks `ResourceState::onUavUsage`).
  3. **Tree species:** it is verified that only the source A is present in the repository (`scripts/content/mesh3d/blender/fir*`); the remaining 7 rocks are delayed until the original Blender models appear.
- **Acceptance results ([report 6.5](../reports/engine/2026-12-08-nanite-phase6/README.md#65-stage--optimization-of-cpu-encode_record-and-vulkan-command-recording)):**
  - On `ryzen-win` RTX 3080 (`highpoly-nanite.bench`, TAAU `0.5`, `1280×720 → 2560×1440`) trajectory `encode_record_ns` beyond the phases 6.4+6.5 reduced with **`1,902 мс`** (`p64-hp-off` native) and `1,625 мс` (`p64-hp-on`) to **`1,284–1,404 мс`** (`p65b-hp-11`, `dt = 8,0 мс` ≈ `125 FPS`, GPU `4,82–4,92 мс`), isolated 6.5b A/B (`0/0 → 1/1`) gave **`−0,302 мс`** to P95 `view-2-flythrough` (`2,439 → 2,137 мс`, `visibility_cpu_ns` mean `0,213 → 0,176 мс`, `−17,4 %`) and `−0,025…−0,041 мс` medians in perspectives; on cooled `perf-trees` (`p65b-trees-11`) zero regression of GPU and faster `p64-trees-on` on all 5 species (`−0,25…−0,75 мс`, `view-1` `18,29 → 17,54 мс`, `view-4` `7,18 → 6,93 мс`).
  - Apple M1 Pro Metal (`JIVAT_MS=1/0`): `gothic-mesh-impostor-test` (`548` CPU, `71 884` GPU `MAE = 0, max = 0` on `EncodeBatch`, `PfxObjects`, `Reactive-clear`, `VisBuffer-Disp-SW`, `vsm_cache_reset.comp`), Challenger (`1M` op. `ResourceState`, `ClusterPagePool`, `vsm_cache_reset`), `engine_layers.py --strict` = `0`, `debt.py` = `0`, `check.py run` (`15/15`) — **PASS**.

---

## Dependency graph and order of execution

```mermaid
flowchart LR
    P61a["6.1a Pre-texture reject ATEST<br/>(quick-win)"] --> P61b["6.1b SW Compute AlphaTest"]
    P61a --> P61c["6.1c VIS_RESOLVE_FOLIAGE<br/>(4-I'm a basket)"]
    P62["6.2 Half-Res probe_ambient<br/>(Joint Bilateral Upsample)"]
    P63["6.3 RT-GI<br/>(2x2 Alloc + Active Relight)"]
    P64["6.4 Reflections half-res<br/>+ VSM skip + Update globals"]
    P65["6.5 CPU encode_record<br/>(+ 7 rock-readiness)"]

    P61c --> P62
    P62 --> P63
    P63 --> P64
    P64 --> P65
```

- The **6.1**, **6.2**, **6.3**, **6.4**, **6.5** are architecturally weakly connected and can be easily retarded separate net PR in `main` strictly in order with cumulative budget check.
- Each stage passes code + rolling flag + GPU contract in `gothic-mesh-impostor-test --gpu` (Apple M1 Pro Metal, `JIVAT_MS=1` and `=0`) + RTX 3080 (`2560×1440` Vulkan) + deterministic parity (`TAA=0`) and compressed prooflist in `reports/engine/2026-12-08-nanite-phase6/README.md` + update of `docs/features/engine-streaming.md` and this plan.

---

## Summary table of stages and expected effect (RTX 3080 `2560×1440` )

| Stage | Contents | Expected gains | Reception test benchs and gates |
|---|---|---|---|
| **6.1** | `VisBuffer-AlphaTest`: pre-texture `zbuffer`/`visBuf64` reject + SW Compute AlphaTest + 4-I'm a basket `VIS_RESOLVE_FOLIAGE` | **`−2,0…4,0 мс`** in forests (`perf-trees`), **`−0,2…0,4 мс`** in `VisBuffer-Resolve` | `perf-trees.bench`, `highpoly-nanite`, Metal `gothic-mesh-impostor-test --gpu`, `MAE ≤ 0,5/255` |
| **6.2** | Half-Res `probe_ambient` + 4-tap depth/normal joint bilateral upsample (**finished**; `OpaqueLighting` dropped off after regression `+5,7…13,2 %` VGPR) | **`−29,3…−38,6 %` Ambient** (**`−0,113…−0,249 мс`**  RTX 3080 `1440p` in all 8 angles) | `highpoly-nanite`, `perf-trees`, `MAE = 0,383/255` (`TAA=0`), Metal `gothic-mesh-impostor-test --gpu` (`51 510` prairie.) |
| **6.3** | `GI-Alloc` 2×2 jitter + `GI-Lighting` active-probe `dispatchIndirect` + stable `relitPeriod` (**finished**) | **`GI-Alloc −48,5…−57,1 %`**, **`GI-Lighting −8,6…−22,9 %`**, **`−1,10 мс` GI woodland** (`−0,71 мс` GPU `view-5`, `−0,17…0,24 мс` nightly) | `highpoly-nanite`, `perf-harbour-night`, `perf-trees`, `MAE = 0,228/255` (`TAA=0`), Metal `gothic-mesh-impostor-test --gpu` (`53 147` prairie.) |
| **6.4** | Half-res/2×2 reflection + GPU-skip of empty `VSM-static-dirty` + batching `Update globals` (**finished**) | **`−0,83 мс` reflection `perf-trees/view-3`** (`GPU −0,77 мс / −4,9 %`), **`Reflections-trace −57…71 %`**, **`VSM-dirty −17…20 %`**, **`Update globals −4,4…14 %`**, `−21,1 МиБ` on `RGBA16F` | `highpoly-nanite`, `perf-harbour-night`, `perf-trees` (`view-3`), `MAE = 0,114/255` (`TAA=0`), Metal `71 616` + VSM `79 159` |
| **6.5** | CPU `encode_record` (`DrawCommands`/`PFX`/`ClusterPagePool`/`VisBuffer`/`VSM`/`Reactive-clear` + `Tempest` Vulkan L1) (**finished**; 7 rocks deposited to source Blender) | **`1,90 → 1,28–1,40 мс`** CPU `encode_record_ns` (Phase 6.4+6.5, `dt=8,0 мс` = `125 FPS` TAAU `0.5`), **`view-2 P95 −0,302 мс`**, `perf-trees GPU −0,25…−0,75 мс` | `highpoly-nanite` (TAAU `0.5`), `perf-trees`, Metal `71 884` (`MAE=0`), `engine_layers --strict`, `debt.py` |

### Estimated cumulative effect of 6 (phase native `2560×1440`, RTX 3080)

- **Town (`highpoly-nanite`, `view-2/3`):** `10,1–10,8 мс` → **`~7,8–8,5 мс`** (**`−2,0…2,5 мс`**, **`+25…30 %` FPS** in native `1440p` without apscale!).
- **Night harbor (`perf-harbour-night`):** `5,9–7,1 мс` → **`~4,7–5,6 мс`** (**`−1,2…1,5 мс`**, **`180–210 FPS`**).
- **Dense forest `AlphaTest` (`perf-trees.bench`, `1 024` fir):** `14,0–21,2 мс` → **`~9,5–14,5 мс`** (**`−4,5…6,5 мс`**, **`+45…55 %` FPS**;  `view-4` `300 м` with imposters — `7,57 → ~6,0 мс`).

---

## Log

- **2026-12-08 (planning the 6 phase after PR #2134):**  `ryzen-win` RTX 3080 (`2560×1440`) profiling to `highpoly-nanite`, `perf-harbour-night` and `perf-trees.bench` set to follow 5 step-up optimizations rendering (`6.1` AlphaTest pre-texture reject / SW / `VIS_RESOLVE_FOLIAGE`, `6.2` combined with `OpaqueLighting`, `6.3` `GI-Alloc` 2×2 + active-probe `GI-Lighting`, `6.4` half-res reflection + VSM zero-skip + `Update globals`, `6.5` CPU `encode_record`).
- **2026-12-08 (Phase 6.1 completed):** implemented 6.1a (`JIVAT_VISBUFFER_ATEST_EARLY_REJECT=1` + `visPayloadCap_=1 048 576`), 6.1b (`JIVAT_VISBUFFER_ATEST_SW=0` opt-in result measurement on RTX 3080: `+0,133…+0,443 мс` due to divergent `textureGrad` in compute vs. HW Mesh Shaders) and 6.1c (`JIVAT_VIS_FOLIAGE_BIN=1`, 4 basket `VIS_RESOLVE_FOLIAGE`). On `ryzen-win` `perf-trees.bench` (1440p) obtained **`−1,67 мс`** (`view-1`, `−8,5 %`) and **`−1,47 мс`** (`view-5`, `−8,1 %`), `VisBuffer-Resolve` accelerated to **`−19,0…22,6 %`**, `highpoly-nanite` without regression (`10,011 / 9,460 / 10,122 мс`), Metal `gothic-mesh-impostor-test --gpu` (`MS=1/0`, `3 097` prov.) passed. [Report 6.1](../reports/engine/2026-12-08-nanite-phase6/README.md#61--visbuffer-alphatest-and-4-basket-vis_resolve_foliage).
- **2026-12-08 (Phase 6.2 completed):** primordial uber- shader `OpaqueLighting` (`DirectSunLight-VSM` + `AmbientLight`) discarded after measurement on RTX 3080 (`+5,7…13,2 %` regression  VGPR pressure/fall of SM occupancy vs L2-cached 2 reading G buffer). The stage is converted to Half-Res `probe_ambient` (`JIVAT_GI_AMBIENT_HALF_RES=1` / `[INTERNAL] giAmbientHalfRes=1`, `probe_ambient_half.comp` unit `probeStoreScale` + 4-tap depth/normal joint bilateral upsample in `probe_ambient_apply.frag`):  **`−29,3…−38,6 %`** (**`−0,113…−0,249 мс`**) is obtained on Ambient in all 8 from `highpoly-nanite` and `perf-trees` (`1440p`), `MAE = 0,383/255` (`TAA=0`, `view-1-closeup`), Metal `gothic-mesh-impostor-test --gpu` (`51 510` Prov `JIVAT_MS=1/0`) and all unit tests passed. [Report 6.2](../reports/engine/2026-12-08-nanite-phase6/README.md#62--half-res-probe_ambient-and-joint-double-sided-apsemble).
- **2026-12-08 (Phase 6.3 completed):** implemented 2×2 jittered `GI-Alloc` (`JIVAT_GI_ALLOC_STRIDE=2` + heating during teleport / light reset) compact indirect-dispatch of active probes (`JIVAT_GI_ACTIVE_DISPATCH=1`, `gi.activeProbes`) and stable `relitPeriod` (`JIVAT_GI_STABLE_RELIT=1`, floor `8u`). On `ryzen-win` RTX 3080 (`1440p`): `GI-Alloc −48,5…−57,1 %`, `GI-Lighting −8,6…−22,9 %`, `perf-harbour-night` GPU Total **`−0,174…−0,239 мс`** (`−2,5…−3,9 %`), `perf-trees/view-5` GI **`−1,104 мс`** (GPU Total **`−0,713 мс` / `−4,0 %`**), `MAE = 0,228/255` (`TAA=0`), Metal `gothic-mesh-impostor-test --gpu` (`53 147` prov `JIVAT_MS=1/0`) and `1 808` boundary samples passed. [Report 6.3](../reports/engine/2026-12-08-nanite-phase6/README.md#63--optimize-rt-gi-gi-alloc--gi-lighting--stable-relitperiod).
- **2026-12-08 (Phase 6.4 completed):** implemented half-res 2×2 reflection (`JIVAT_REFL_HALF_RES=1`), GPU-skip empty `VSM-static-dirty` + conditional `copyVsmFrame` (`JIVAT_VSM_EMPTY_SKIP=1`), batching `Update globals` (`copy_globals.comp`, `visClear` instead CPU zero-upload `pagePriorityGpu_`single staging in `DrawCommands::commit`, `JIVAT_GLOBALS_BATCH=1` + `JIVAT_GLOBALS_PROFILE_MARKERS=0`). On `ryzen-win` RTX 3080 (`1440p`): `perf-trees/view-3` reflections **`−0,830 мс` (`−43,8 %`)**, GPU Total **`−0,773 мс` (`−4,9 %`)**; `Reflections-trace −55…71 %`, `SurfaceRefl-trace −28…58 %`, `VSM-static-dirty −17…20 %` cache-on, `Update globals −4,4…14,0 %` (`Globals-ubo = 0,0031 мс`); `MAE = 0,114/255` (`TAA=0`), Metal `71 616` + VSM `79 159` passed. [Report 6.4](../reports/engine/2026-12-08-nanite-phase6/README.md#64--half-res-reflection-gpu-skip-vsm-and-batching-update-globals).
- **2026-12-08 (6.5 phase completed, 7 rocks delayed):** batching commands and in-line submarkers `Encode*` (`EncodeBatchOpt`, `BakedDrawTable`, `PassBindState`/`PfxBindState`, `Grass` marker skip), deep optimizations on `p65-hp-prof` measurements in `ClusterPagePool::prepareFrame`,  `VisBuffer-Disp-SW` ×2 elysis at `dispSwPx <= 0`, fusion of `VSM-cache-sync` (`vsm_cache_reset.comp`), convolution `Reactive-clear` and Vulkan fast-paths in `Tempest` (`JIVAT_VK_ENCODE_BATCH=1`: L1 bindless cache + `VPoolCache::epoch`, inline `labelBuf[48]`, `VPushDescriptor::write()`, lock-free `VTexture::mipViews`, `ResourceState` bitmask). On `ryzen-win` `highpoly-nanite` TAAU `0.5`: `encode_record_ns` **`1,284–1,404 мс`** (`dt = 8,0 мс`, **`view-2 P95 −0,302 мс`**),  `perf-trees` GPU **`−0,25…−0,75 мс`** cooled in all 5 angles; Metal `548` CPU + `71 884` GPU (`MS=1/0`, `MAE=0`), Challenger (`1M` op. `ResourceState`) and all the checks passed. [Report 6.5](../reports/engine/2026-12-08-nanite-phase6/README.md#65-stage--optimization-of-cpu-encode_record-and-vulkan-command-recording).
- **2026-12-30 ([#3148](https://github.com/kaifaty/GothicAI/issues/3148), the 6.3 convergence check):** the check used to go from 19:52 to 20:10, before the sunset, and averaged the whole frame with its sky: at 20:10 the prop is 104,8 of 255 with GI and 103,9 without it, so the check would have passed with GI off. Over the sunset, on RTX 3090 (Vulkan, Linux): day 127,3, the first night frame 254,5, after 66 frames 64,27, steady night 64,29 (33,5 with GI off, which also turns the eye's adaptation off), no reset of the light. With the integration of the probes switched off for a trial the prop stays at 254,5 and the check fails. Three other blocks of `--gpu` stopped it before 6.3 on Vulkan and are repaired: the visibility of the landscape is asked for after a frame, the synthetic depth pass binds the water plants' maps and the page pool, and 6.1a is compared without GI, whose rays differ between two runs with the same settings (1/255 in single pixels). The whole `--gpu` run passes there; Metal was not rerun.
